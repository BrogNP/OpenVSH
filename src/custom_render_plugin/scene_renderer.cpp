// The frame follows Nagare (MIT, see NAGARE-LICENSE.txt), which traced it in 4.93.
#include "custom_render_plugin/scene_renderer.h"

#include "custom_render_plugin/firmware_files.h"
#include "custom_render_plugin/smooth.h"
#include "paf/log.h"
#include "platform/local_time.h"
#include "platform/path_resolver.h"

#include "backdrop_frag.h"
#include "backdrop_music_frag.h"
#include "composite_frag.h"
#include "copy_frag.h"
#include "fullscreen_vert.h"
#include "gaussian_frag.h"
#include "glare_apply_frag.h"
#include "glare_level_frag.h"
#include "glare_source_frag.h"
#include "particle_glare_frag.h"
#include "particle_glare_vert.h"
#include "particle_quad_frag.h"
#include "particle_quad_vert.h"
#include "wave_frag.h"
#include "wave_vert.h"

#include <cstddef>
#include <format>
#include <fstream>
#include <iterator>
#include <span>
#include <stdexcept>
#include <utility>

namespace custom_render {
namespace {

using Vec4 = std::array<float, 4>;

constexpr float kShaderFade = 2.0f;  // 0x21A4C

// The one thing the scene needs that is not in dev_flash's resources: a table
// inside custom_render_plugin.sprx, which tools/extract_wave_start.py copies out.
std::optional<Wave::Start> ReadWaveStart() {
    const platform::PathResolver* const paths = platform::PathResolver::Current();
    const auto module =
        paths ? paths->Module("/dev_flash/vsh/module/custom_render_plugin.sprx") : std::nullopt;
    if (!module) return std::nullopt;
    const auto path = module->parent_path() / "custom_render_plugin.wave";
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        paf::Log("custom_render_plugin: no wave: {} is missing. "
                 "tools/extract_wave_start.py makes it from the decrypted plugin.",
                 path.string());
        return std::nullopt;
    }
    const Bytes data{std::istreambuf_iterator<char>(file), {}};
    auto start = Wave::ReadStart(data);
    if (!start) {
        paf::Log("custom_render_plugin: no wave: {}: {}", path.string(), start.error());
        return std::nullopt;
    }
    return *start;
}

gfx::Draw& Add(gfx::DrawList& list, gfx::PipelineId pipeline, gfx::TextureId target,
               gfx::TextureId texture = gfx::kNoTexture) {
    gfx::Draw& draw = list.emplace_back();
    draw.pipeline = pipeline;
    draw.target = target;
    draw.textures[0] = texture;
    return draw;
}

}  // namespace

std::expected<SceneAssets, std::string> SceneAssets::Load() try {
    SceneAssets assets;
    const cxml::Qrc lines = OpenArchive("/dev_flash/vsh/resource/qgl/lines.qrc");
    auto sets = SceneSettings::LoadSets(lines);
    if (!sets) return std::unexpected(sets.error());
    assets.settings = std::move(*sets);
    for (int month = 0; month < 12; ++month) {
        assets.day[month] =
            ReadDds(Need(lines, std::format("textures/month_bg/rgb/{:02}.dds", month + 1)));
        assets.night[month] =
            ReadDds(Need(lines, std::format("textures/month_bg/night/{:02}.dds", month + 1)));
    }
    assets.fresnel = ReadTga(Need(lines, "textures/TGA/freslut1.tga"));
    assets.iridescent = ReadTga(Need(lines, "particles/proc_iridescent.tga"));
    assets.wave = ReadWaveStart();
    return assets;
} catch (const std::runtime_error& error) {
    return std::unexpected(error.what());
}

SceneRenderer::SceneRenderer(gfx::Renderer& renderer, SceneAssets assets)
    : scene_(std::move(assets.settings), platform::LocalTime()) {
    using enum gfx::Blend;
    using enum gfx::Format;
    if (assets.wave) wave_.emplace(*assets.wave);

    copy_ = renderer.CreatePipeline(fullscreen_vert, copy_frag, None, Rgba16F);
    backdrop_ = renderer.CreatePipeline(fullscreen_vert, backdrop_frag, Alpha, Rgba16F);
    backdrop_music_ = renderer.CreatePipeline(fullscreen_vert, backdrop_music_frag, Alpha, Rgba16F);
    wave_lines_ = renderer.CreatePipeline(wave_vert, wave_frag, gfx::Blend::Add, Bgra8);
    composite_ = renderer.CreatePipeline(fullscreen_vert, composite_frag, None, Bgra8);
    glare_source_ = renderer.CreatePipeline(fullscreen_vert, glare_source_frag, None, Rgba16F);
    gaussian_ = renderer.CreatePipeline(fullscreen_vert, gaussian_frag, None, Rgba16F);
    glare_level_ =
        renderer.CreatePipeline(fullscreen_vert, glare_level_frag, gfx::Blend::Add, Rgba16F);
    glare_apply_ =
        renderer.CreatePipeline(fullscreen_vert, glare_apply_frag, gfx::Blend::Add, Bgra8);
    quads_ = renderer.CreatePipeline(particle_quad_vert, particle_quad_frag, gfx::Blend::Add, Bgra8);
    glares_ =
        renderer.CreatePipeline(particle_glare_vert, particle_glare_frag, gfx::Blend::Add, Bgra8);

    for (int month = 0; month < 12; ++month) {
        day_[month] = Upload(renderer, assets.day[month]);
        night_[month] = Upload(renderer, assets.night[month]);
    }
    stripes_ = Upload(renderer, StripesTexture());
    fresnel_ = Upload(renderer, assets.fresnel);
    encode_ = Upload(renderer, EncodeTexture());
    iridescent_ = Upload(renderer, assets.iridescent);

    back_ = renderer.CreateTarget(Rgba16F, 64, 32);
    snapshot_ = renderer.CreateTarget(Rgba16F, 64, 32);
    light_ = renderer.CreateScreenTarget(Bgra8);
    glare_pre_ = renderer.CreateTarget(Rgba16F, 128, 540);
    glare_sum_ = renderer.CreateTarget(Rgba16F, 128, 64);
    std::uint32_t width = 128, height = 64;
    for (Level& level : levels_) {
        level = {renderer.CreateTarget(Rgba16F, width, height),
                 renderer.CreateTarget(Rgba16F, width, height),
                 renderer.CreateTarget(Rgba16F, width, height), static_cast<float>(width),
                 static_cast<float>(height)};
        width /= 2;
        height /= 2;
    }
}

void SceneRenderer::Restart() {
    restarts_ = scene_.restarts();
    if (wave_) wave_->Reset();
    particles_.Reset();
    clear_backdrop_ = true;
}

void SceneRenderer::Draw(paf::DrawContext& context, float seconds, const std::tm& now) {
    if (context.width == 0 || context.height == 0) return;
    scene_.Advance(seconds, now);
    if (restarts_ != scene_.restarts()) Restart();
    const double aspect = static_cast<double>(context.width) / context.height;
    if (wave_) {
        wave_->Advance(scene_.settings(), seconds, aspect);
        particles_.Advance(scene_.settings(), *wave_, seconds, aspect,
                           static_cast<int>(context.height));
    }
    // 0x1B128: PAF darkens everything on a standard definition output.
    gamma_ = context.height > 576 ? 1.0f : 0.8f;
    FillNoise(noise_, noise_counter_, scene_.settings()[Param::Dither]);

    DrawBackdrop(context.list, seconds);
    if (wave_) DrawWave(context.list);
    Composite(context);
    DrawGlare(context.list);
    if (wave_) DrawParticles(context);
}

void SceneRenderer::DrawBackdrop(gfx::DrawList& list, float seconds) {
    const SceneSettings& settings = scene_.settings();
    const bool music = settings[Param::ColourShader] == 1.0f;
    const Moment& moment = scene_.moment();
    if (moment.serial != shown_serial_) {
        if (shown_serial_ == 0) music_ = music;
        shown_serial_ = moment.serial;
        shown_ = moment;
        backdrop_length_ = moment.seconds;
        backdrop_time_ = 0.0f;
        copy_backdrop_ = true;
    }
    if (music != music_) {
        music_ = music;
        backdrop_length_ = kShaderFade;
        backdrop_time_ = 0.0f;
        copy_backdrop_ = true;
    }
    if (std::exchange(copy_backdrop_, false)) {
        // A cleared target to begin with, else what is there now.
        const bool black = std::exchange(clear_backdrop_, false);
        Add(list, copy_, snapshot_, black ? gfx::kNoTexture : back_);
    }
    Add(list, copy_, back_, snapshot_);

    struct {
        Vec4 clocks, mixes;
    } constants{};
    const BackdropClocks clocks = ClocksAt(settings, shown_);
    const float alpha = Smoothstep(0.0f, backdrop_length_, backdrop_time_);
    constants.clocks = {clocks.day_time, clocks.night_time, clocks.month_time,
                        clocks.night_brightness};
    constants.mixes = {clocks.night_day_blend, 0.0f, alpha, 0.0f};
    gfx::Draw& draw = Add(list, music_ ? backdrop_music_ : backdrop_, back_);
    if (!music_) {
        draw.textures = {day_[clocks.this_month], day_[clocks.next_month],
                         night_[clocks.this_month], night_[clocks.next_month]};
    }
    draw.SetConstants(constants);
    if (backdrop_time_ < 1.5f * backdrop_length_) backdrop_time_ += seconds;
}

void SceneRenderer::DrawWave(gfx::DrawList& list) {
    const SceneSettings& s = scene_.settings();
    struct {
        Vec4 look, stripes;
    } constants{{s[Param::MipmapBias], s[Param::Brightness], s[Param::Fresnel], 0.0f},
                {s[Param::Spacing], s[Param::Thinness], 0.0f, 0.0f}};
    gfx::Draw& draw = Add(list, wave_lines_, light_, stripes_);
    draw.clear = true;
    draw.textures = {stripes_, fresnel_, encode_, gfx::kNoTexture};
    draw.data = std::as_bytes(wave_->mesh());
    draw.vertices = Wave::kMesh * 2;
    draw.instances = Wave::kMesh - 1;
    draw.SetConstants(constants);
}

void SceneRenderer::Composite(const paf::DrawContext& context) {
    const SceneSettings& s = scene_.settings();
    const float fade = scene_.fade();
    const auto colour = [&](Param red, Param green, Param blue) {
        return Vec4{s[red] * fade, s[green] * fade, s[blue] * fade, 0.0f};
    };
    const float white = s[Param::WhiteLevel];
    struct {
        std::array<Vec4, 4> colours;
        Vec4 tone, pixel;
    } constants{
        {colour(Param::Colour1R, Param::Colour1G, Param::Colour1B),
         colour(Param::Colour2R, Param::Colour2G, Param::Colour2B),
         colour(Param::Colour3R, Param::Colour3G, Param::Colour3B),
         colour(Param::Colour4R, Param::Colour4G, Param::Colour4B)},
        {s[Param::Exposure], white != 0.0f ? 1.0f / (white * white) : 0.0f, s[Param::GlareThresh],
         gamma_},
        {1.0f / static_cast<float>(context.width), 1.0f / static_cast<float>(context.height),
         0.0f, 0.0f}};
    gfx::Draw& draw = Add(context.list, composite_, gfx::kScreen, back_);
    if (wave_) draw.textures[1] = light_;
    draw.data = std::as_bytes(std::span(noise_));
    draw.SetConstants(constants);
}

void SceneRenderer::DrawGlare(gfx::DrawList& list) {
    const GlareWeights weights = GlareAt(scene_.settings());
    Add(list, glare_source_, glare_pre_, gfx::kScreen);
    gfx::TextureId last = glare_pre_;
    for (const Level& level : levels_) {
        Add(list, copy_, level.source, last);
        last = level.source;
    }
    struct {
        std::array<Vec4, GlareWeights::kTaps> weights;
        Vec4 offset;
    } blur{weights.blur, {}};
    for (const Level& level : levels_) {
        blur.offset = {1.0f / level.width, 0.0f, 0.0f, 0.0f};
        Add(list, gaussian_, level.across, level.source).SetConstants(blur);
        blur.offset = {0.0f, 1.0f / level.height, 0.0f, 0.0f};
        Add(list, gaussian_, level.down, level.across).SetConstants(blur);
    }
    for (std::size_t i = levels_.size(); i-- > 0;) {
        gfx::Draw& draw = Add(list, glare_level_, glare_sum_, levels_[i].down);
        draw.clear = i + 1 == levels_.size();
        draw.SetConstants(Vec4{weights.levels[i], 0.0f, 0.0f, 0.0f});
    }
    Add(list, glare_apply_, gfx::kScreen, glare_sum_).data = std::as_bytes(std::span(noise_));
}

void SceneRenderer::DrawParticles(const paf::DrawContext& context) {
    if (particles_.records().empty()) return;
    const SceneSettings& s = particles_.settings();
    const Projection p =
        SceneProjection(static_cast<double>(context.width) / static_cast<double>(context.height));
    // Matches shaders/particle_constants.glsl.
    struct ParticleConstants {
        Vec4 projection, spot, attenuation, light, focus, focus_curves, particle_size, darkness,
            near_control, transparency, glare;
    } constants{
        {static_cast<float>(p.p00), static_cast<float>(p.p11), static_cast<float>(p.p22),
         static_cast<float>(p.p23)},
        {s[Param::SpotPosX], s[Param::SpotPosY], s[Param::SpotPosZ], static_cast<float>(kEyeZ)},
        {s[Param::SpotAttnX], s[Param::SpotAttnY], s[Param::SpotAttnZ], 0.0f},
        {s[Param::LambertCoeff], s[Param::SpecularCoeff], s[Param::ParticleExposure],
         s[Param::SpecularPower]},
        {s[Param::NearFocus], s[Param::NearFocus] + s[Param::NearFocusDist], s[Param::FarFocus],
         s[Param::FarFocus] + s[Param::FarFocusDist]},
        {s[Param::NearFocusPow], s[Param::FarFocusPow], static_cast<float>(kFovY), 0.0f},
        {s[Param::SizeMiddle], s[Param::SizeNear], s[Param::SizeFar], 0.0f},
        {s[Param::NearDarkness], s[Param::FarDarkness], s[Param::IridescentExp],
         s[Param::ColorControl]},
        {s[Param::SizeAlign], s[Param::NearFuzziness], s[Param::NearAlign],
         scene_.fade() * gamma_},
        {s[Param::ParticleFresnel], s[Param::GlobalAlpha], 0.0f, 0.0f},
        {s[Param::Glare], s[Param::GlareScale], s[Param::GlareP1], s[Param::GlareP2]}};
    for (const gfx::PipelineId pipeline : {quads_, glares_}) {
        gfx::Draw& draw = Add(context.list, pipeline, gfx::kScreen, iridescent_);
        draw.data = std::as_bytes(particles_.records());
        draw.instances = static_cast<std::uint32_t>(particles_.records().size());
        draw.SetConstants(constants);
    }
}

}  // namespace custom_render
