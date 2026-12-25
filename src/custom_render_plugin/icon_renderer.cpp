#include "custom_render_plugin/icon_renderer.h"

#include "custom_render_plugin/firmware_files.h"
#include "custom_render_plugin/smooth.h"

#include "capture_frag.h"
#include "fullscreen_vert.h"
#include "icon_frag.h"
#include "icon_vert.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace custom_render {
namespace {

using Vec4 = std::array<float, 4>;

constexpr float kPi = std::numbers::pi_v<float>;
constexpr int kCaptureSide = 128;  // 0x451C0

// Matches shaders/icon_constants.glsl.
struct IconConstants {
    std::array<Vec4, 4> packed_light;
    Vec4 changing_colour;
    Vec4 ambient;
    Vec4 exposure;
    Vec4 refract_params;
    Vec4 eye;
    Vec4 env_rot;
    Vec4 shadow;
    std::array<Vec4, 3> luminance;
    Vec4 rect;
    Vec4 background_ratio;
};
static_assert(sizeof(IconConstants) == 256);

// 0x3F7B4: bilinear, wrapping at the edges so December runs into January.
std::array<float, 3> Sample(const Image& image, TimeColour at) {
    const float x = at.u * static_cast<float>(image.width) - 0.5f;
    const float y = at.v * static_cast<float>(image.height) - 0.5f;
    const auto pixel = [&](int px, int py, int channel) {
        const int w = static_cast<int>(image.width);
        const int h = static_cast<int>(image.height);
        const int index = ((py % h + h) % h * w + (px % w + w) % w) * 4 + channel;
        return static_cast<float>(image.pixels[index]) / 255.0f;
    };
    const int left = static_cast<int>(std::floor(x));
    const int top = static_cast<int>(std::floor(y));
    const float fx = x - static_cast<float>(left);
    const float fy = y - static_cast<float>(top);
    std::array<float, 3> rgb{};
    for (int i = 0; i < 3; ++i) {
        const int channel = 2 - i;  // stored as B, G, R
        rgb[i] = std::lerp(
            std::lerp(pixel(left, top, channel), pixel(left + 1, top, channel), fx),
            std::lerp(pixel(left, top + 1, channel), pixel(left + 1, top + 1, channel), fx), fy);
    }
    return rgb;
}

// 0x3FC08.
paf::Vec3 LightDirection(float ang_z, float ang_x) {
    const float polar = ang_z * kPi / 180.0f;
    const float around = ang_x * kPi / 180.0f;
    return {std::sin(polar) * std::cos(around), std::sin(polar) * std::sin(around),
            std::cos(polar)};
}

// 0x45318, 0x3C830 and 0x3C584: a parabola through three points whose heights
// GLASS scales, written as two roots and a coefficient per term.
std::array<Vec4, 3> LuminanceCurve(float glass) {
    constexpr float x0 = 0.20443f, x1 = 0.544441f, x2 = 1.0f;
    const float y0 = -0.736614f * glass, y1 = -0.259981f * glass, y2 = 0.0f;
    return {{{x1, x2, y0 / ((x0 - x1) * (x0 - x2)), 0.0f},
             {x0, x2, y1 / ((x1 - x0) * (x1 - x2)), 0.0f},
             {x0, x1, y2 / ((x2 - x0) * (x2 - x1)), 0.0f}}};
}

}  // namespace

std::expected<IconAssets, std::string> IconAssets::Load() try {
    IconAssets assets;
    const cxml::Qrc textures = OpenArchive("/dev_flash/vsh/resource/qgl/icontex.qrc");
    for (int i = 1; i <= kIconCount; ++i) {
        assets.icons[i] = ReadDds(Need(textures, std::format("{}n", i)));
    }
    assets.diffuse = ReadDds(Need(textures, "dif"));

    const cxml::Qrc shared = OpenArchive("/dev_flash/vsh/resource/qgl/icons.qrc");
    assets.environment = ReadDds(Need(shared, "widgets/other/texenv.dds"));
    assets.time_colours = ReadBmp(Need(shared, "widgets/other/amb.bmp"));
    IconSettings base;
    if (const auto ok = base.Apply(Need(shared, "ICONS.mnu")); !ok) {
        throw std::runtime_error(ok.error());
    }
    for (const char* set : {"override/night", "override/yoake", "override/day", "override/higure"}) {
        IconSettings settings = base;
        if (const auto ok = settings.Apply(Need(shared, std::format("{}/ICONS.mnu", set))); !ok) {
            throw std::runtime_error(std::format("{}: {}", set, ok.error()));
        }
        assets.settings.emplace(set, settings);
    }
    return assets;
} catch (const std::runtime_error& error) {
    return std::unexpected(error.what());
}

IconRenderer::IconRenderer(gfx::Renderer& renderer, IconAssets assets)
    : pipeline_(renderer.CreatePipeline(icon_vert, icon_frag)),
      diffuse_(Upload(renderer, assets.diffuse)),
      environment_(Upload(renderer, assets.environment)),
      capture_pipeline_(
          renderer.CreatePipeline(fullscreen_vert, capture_frag, gfx::Blend::None)),
      time_colours_(std::move(assets.time_colours)),
      settings_(std::move(assets.settings)) {
    for (int i = 1; i <= IconAssets::kIconCount; ++i) {
        icons_[i] = Upload(renderer, assets.icons[i]);
        has_icon_[i] = true;
    }
    for (int i = 0; i < kMaxCapture; ++i) {
        const auto side = static_cast<std::uint32_t>(kCaptureSide * (i + 1));
        captures_[i] = renderer.CreateTarget(gfx::Format::Bgra8, side, side);
    }
}

bool IconRenderer::HasIcon(int number) const {
    return number > 0 && number <= IconAssets::kIconCount && has_icon_[number];
}

void IconRenderer::BeginFrame(const Scene& scene, float seconds) {
    const float day = scene.cycle_day_fraction();
    // The clock's own steps are too small to see, so only a jump has to ease in.
    constexpr float kJump = 60.0f / 86400.0f;
    if (day_ >= 0.0f && std::abs(day - day_) > kJump) {
        from_ = current_;
        ease_ = 0.0f;
    }
    day_ = day;
    ease_ = std::min(ease_ + seconds, kEaseSeconds);
    // This is what the default theme does. Custom themes always use the night
    // set and no time colour or brightness curve.
    const DayPhase phase = PhaseAt(day);
    current_ = IconSettings::Blend(settings_.find(phase.from)->second,
                                   settings_.find(phase.to)->second,
                                   Smoothstep(0.0f, 1.0f, phase.blend));
    if (ease_ < kEaseSeconds) {
        current_ = IconSettings::Blend(from_, current_, Smoothstep(0.0f, kEaseSeconds, ease_));
    }
    const Moment& moment = scene.moment();
    time_colour_ =
        Sample(time_colours_, TimeColourAt(moment.day_fraction, moment.month, moment.day));
    frame_ = (frame_ + 1) % 700;
}

void IconRenderer::Draw(paf::DrawContext& context, int number, const paf::Vec3& centre,
                        const paf::Vec3& size, float alpha) const {
    if (!HasIcon(number)) return;
    const auto s = [this](Setting setting) { return current_[setting]; };
    const paf::Vec3 light1 = LightDirection(s(Setting::Lit1AngZ), s(Setting::Lit1AngX));
    const paf::Vec3 light2 = LightDirection(s(Setting::Lit2AngZ), s(Setting::Lit2AngX));
    const float turn = static_cast<float>(frame_) * 2.0f * kPi / 700.0f;
    const float scale = size.x * 1.05f;  // 0x91E5C
    const float refraction = s(Setting::RefrScl);
    constexpr float kScreenWidth = 1920.0f, kScreenHeight = 1080.0f;
    const float depth = paf::DepthScale(centre.z);
    // The firmware picks the bias, and a supersampled shader at 720 lines and
    // below, from the output height. Only the bias is ported.
    const float mip_bias =
        context.height > 720 ? 0.0f : context.height > 576 ? -0.4f : -0.8f;

    IconConstants c{};
    c.packed_light = {{{s(Setting::AttnDiff), light1.x, light2.x, 0.0f},
                       {s(Setting::AttnSpec1), light1.y, light2.y, 0.0f},
                       {s(Setting::AttnSpec2), light1.z, light2.z, 0.0f},
                       {s(Setting::AttnEnv), s(Setting::Spec1Pow), s(Setting::Spec2Pow), 0.0f}}};
    c.changing_colour = {time_colour_[0], time_colour_[1], time_colour_[2],
                         s(Setting::TimeColorMix)};
    c.ambient = {s(Setting::AmbR), s(Setting::AmbG), s(Setting::AmbB), alpha};
    c.exposure = {s(Setting::Expose), 0.0f, 0.0f, 0.0f};
    c.refract_params = {s(Setting::RefrR) * refraction, s(Setting::RefrG) * refraction,
                        s(Setting::RefrB) * refraction, s(Setting::RefrTweak)};
    // The camera as seen from the icon: the last row of the inverse of its matrix
    // (0x40754), less the constant at 0x943A0.
    c.eye = {-centre.x - 400.0f, -centre.y, paf::kCameraDistance - centre.z, scale};
    c.env_rot = {std::cos(turn), std::sin(turn), 1.0f, 0.0f};
    c.shadow = {s(Setting::ShadowStren), s(Setting::ShadowX), s(Setting::ShadowY), 0.0f};
    c.luminance = LuminanceCurve(s(Setting::Glass));
    c.rect = {centre.x * depth / (kScreenWidth / 2), centre.y * depth / (kScreenHeight / 2),
              scale * depth / (kScreenWidth / 2), scale * depth / (kScreenHeight / 2)};
    // 0x6FD80: the pixels around the icon, icons drawn before it included. They
    // stay sharp: REFR BLUR picks a mipmap level, but the copy has only one.
    const int scale_up =
        std::clamp(static_cast<int>((context.height + 1079) / 1080), 1, kMaxCapture);
    const float side = static_cast<float>(kCaptureSide * scale_up);
    const float width = static_cast<float>(context.width);
    const float height = static_cast<float>(context.height);
    c.background_ratio = {width / side, height / side, mip_bias, 0.0f};
    const float x = std::trunc(width * (c.rect[0] * 0.5f + 0.5f));
    const float y = std::trunc(height * (c.rect[1] * 0.5f + 0.5f));  // from the bottom
    const gfx::TextureId capture = captures_[scale_up - 1];
    gfx::Draw& copy = context.list.emplace_back();
    copy.pipeline = capture_pipeline_;
    copy.target = capture;
    copy.textures[0] = gfx::kScreen;
    copy.SetConstants(Vec4{(x - side * 0.5f) / width, 1.0f - (y - side * 0.5f) / height,
                           side / width, -side / height});

    gfx::Draw& draw = context.list.emplace_back();
    draw.pipeline = pipeline_;
    draw.textures = {icons_[number], diffuse_, environment_, capture};
    draw.SetConstants(c);
}

}  // namespace custom_render
