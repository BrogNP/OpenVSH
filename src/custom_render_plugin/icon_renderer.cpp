#include "custom_render_plugin/icon_renderer.h"

#include "cxml/qrc.h"
#include "paf/log.h"
#include "platform/path_resolver.h"

#include "icon_frag.h"
#include "icon_vert.h"

#include <algorithm>
#include <cmath>
#include <ctime>
#include <format>
#include <numbers>
#include <stdexcept>
#include <vector>

namespace custom_render {
namespace {

using Bytes = std::vector<std::uint8_t>;
using Vec4 = std::array<float, 4>;

constexpr float kPi = std::numbers::pi_v<float>;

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

std::uint32_t Le32(const Bytes& data, std::size_t offset) {
    if (offset + 4 > data.size()) throw std::runtime_error("the file is too short");
    return data[offset] | data[offset + 1] << 8 | data[offset + 2] << 16 |
           std::uint32_t{data[offset + 3]} << 24;
}

const Bytes& Need(const cxml::Qrc& qrc, std::string_view name) {
    const Bytes* const file = qrc.Find(name);
    if (!file) throw std::runtime_error(std::format("{} is missing", name));
    return *file;
}

// Every texture here is an uncompressed DDS stored as B, G, R, A.
Image ReadDds(const Bytes& file) {
    constexpr std::size_t kHeader = 128;
    if (Le32(file, 0) != 0x20534444 || Le32(file, 0x58) != 32 || Le32(file, 0x5C) != 0x00FF0000) {
        throw std::runtime_error("unexpected DDS format");
    }
    Image image{Le32(file, 0x10), Le32(file, 0x0C), std::max(Le32(file, 0x1C), 1u), {}};
    if (image.width == 0 || image.width > 4096 || image.height == 0 || image.height > 4096 ||
        image.levels > 13) {
        throw std::runtime_error("unreasonable DDS size");
    }
    std::size_t size = 0;
    for (std::uint32_t i = 0; i < image.levels; ++i) {
        size += std::size_t{4} * std::max(image.width >> i, 1u) * std::max(image.height >> i, 1u);
    }
    if (file.size() < kHeader + size) throw std::runtime_error("the DDS is cut short");
    image.pixels.assign(file.begin() + kHeader, file.begin() + kHeader + size);
    return image;
}

// An 8-bit BMP with a palette, stored bottom row first.
Image ReadBmp(const Bytes& file) {
    const std::uint32_t data = Le32(file, 0x0A);
    Image image{Le32(file, 0x12), Le32(file, 0x16), 1, {}};
    if (file[0] != 'B' || file[1] != 'M' || (Le32(file, 0x1C) & 0xFFFF) != 8 ||
        Le32(file, 0x1E) != 0 || image.width == 0 || image.width > 256 || image.height == 0 ||
        image.height > 256) {
        throw std::runtime_error("unexpected BMP format");
    }
    const std::size_t palette = std::size_t{0x0E} + Le32(file, 0x0E);
    const std::size_t pitch = (image.width + 3) & ~3u;
    for (std::uint32_t y = image.height; y-- > 0;) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const std::size_t at = data + y * pitch + x;
            if (at >= file.size()) throw std::runtime_error("the BMP is cut short");
            const std::uint32_t colour = Le32(file, palette + std::size_t{file[at]} * 4);
            for (int shift = 0; shift < 32; shift += 8) {
                image.pixels.push_back(static_cast<std::uint8_t>(colour >> shift));
            }
        }
    }
    return image;
}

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

cxml::Qrc OpenArchive(const char* path) {
    const platform::PathResolver* const resolver = platform::PathResolver::Current();
    if (!resolver) throw std::runtime_error("no firmware folder");
    const auto file = resolver->Read(path);
    if (!file) throw std::runtime_error(file.error());
    auto qrc = cxml::Qrc::Parse(*file);
    if (!qrc) throw std::runtime_error(std::format("{}: {}", path, qrc.error()));
    return std::move(*qrc);
}

gfx::TextureId Upload(gfx::Renderer& renderer, const Image& image) {
    return renderer.CreateTexture(image.width, image.height, image.levels, image.pixels);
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
      // The firmware copies and blurs what is behind each icon. Until the wave
      // exists that is always black.
      background_(renderer.CreateTexture(1, 1, 1, std::array<std::uint8_t, 4>{0, 0, 0, 255})),
      time_colours_(std::move(assets.time_colours)),
      settings_(std::move(assets.settings)) {
    for (int i = 1; i <= IconAssets::kIconCount; ++i) {
        icons_[i] = Upload(renderer, assets.icons[i]);
        has_icon_[i] = true;
    }
}

bool IconRenderer::HasIcon(int number) const {
    return number > 0 && number <= IconAssets::kIconCount && has_icon_[number];
}

void IconRenderer::BeginFrame() {
    const std::time_t now = std::time(nullptr);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    const float day =
        static_cast<float>(local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec) / 86400.0f;
    // This is what the default theme does. Custom themes always use the night
    // set and no time colour or brightness curve.
    const DayPhase phase = PhaseAt(day);
    current_ = IconSettings::Blend(settings_.find(phase.from)->second,
                                   settings_.find(phase.to)->second, phase.blend);
    time_colour_ = Sample(time_colours_, TimeColourAt(day, local.tm_mon + 1, local.tm_mday));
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
    // Every paf::PhCamera sits 2.5 screen heights back (0x3A2270).
    constexpr float kScreenWidth = 1920.0f, kScreenHeight = 1080.0f;
    constexpr float kCameraDistance = kScreenHeight * 2.5f;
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
    c.eye = {centre.x - 400.0f, centre.y, centre.z - kCameraDistance, scale};
    c.env_rot = {std::cos(turn), std::sin(turn), 1.0f, 0.0f};
    c.shadow = {s(Setting::ShadowStren), s(Setting::ShadowX), s(Setting::ShadowY), 0.0f};
    c.luminance = LuminanceCurve(s(Setting::Glass));
    c.rect = {centre.x / (kScreenWidth / 2), centre.y / (kScreenHeight / 2),
              scale / (kScreenWidth / 2), scale / (kScreenHeight / 2)};
    c.background_ratio = {static_cast<float>(context.width) / 128.0f,
                          static_cast<float>(context.height) / 128.0f, mip_bias, 0.0f};

    gfx::Draw& draw = context.list.emplace_back();
    draw.pipeline = pipeline_;
    draw.textures = {icons_[number], diffuse_, environment_, background_};
    draw.SetConstants(c);
}

}  // namespace custom_render
