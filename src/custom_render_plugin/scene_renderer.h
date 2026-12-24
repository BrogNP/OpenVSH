#pragma once

#include "custom_render_plugin/particles.h"
#include "custom_render_plugin/scene.h"
#include "custom_render_plugin/scene_tables.h"
#include "custom_render_plugin/wave.h"
#include "gfx/image.h"
#include "gfx/renderer.h"
#include "paf/custom_render.h"

#include <array>
#include <ctime>
#include <expected>
#include <optional>
#include <string>

namespace custom_render {

// Everything the background reads from lines.qrc, and where the wave starts.
struct SceneAssets {
    SceneSettings::Sets settings;
    std::array<gfx::Image, 12> day, night;  // month_bg, from January
    gfx::Image fresnel, iridescent;
    std::optional<Wave::Start> wave;  // without it there is no wave and no sparkles

    // Any thread.
    static std::expected<SceneAssets, std::string> Load();
};

// Draws what is behind the menu: the colours of the hour and month, the wave,
// its glare and the sparkles.
class SceneRenderer {
public:
    // Main thread. Throws std::runtime_error if the GPU refuses something.
    SceneRenderer(gfx::Renderer& renderer, SceneAssets assets);

    // Once a frame, before anything else draws.
    void Draw(paf::DrawContext& context, float seconds, const std::tm& now);

    Scene& scene() { return scene_; }
    // Null when there is no wave.
    Particles* particles() { return wave_ ? &particles_ : nullptr; }

private:
    void Restart();
    void DrawBackdrop(gfx::DrawList& list, float seconds);
    void DrawWave(gfx::DrawList& list);
    void Composite(const paf::DrawContext& context);
    void DrawGlare(gfx::DrawList& list);
    void DrawParticles(const paf::DrawContext& context);

    Scene scene_;
    std::optional<Wave> wave_;
    Particles particles_;
    unsigned restarts_ = 0;

    // The backdrop eases from a copy of itself to the moment last handed over. 0x4FC40.
    unsigned shown_serial_ = 0;
    bool music_ = false;  // COLOUR SHADER
    float backdrop_time_ = 0.0f, backdrop_length_ = 0.0f;
    bool copy_backdrop_ = false, clear_backdrop_ = true;
    Moment shown_{};

    Noise noise_{};
    std::uint32_t noise_counter_ = 0;
    float gamma_ = 1.0f;

    gfx::PipelineId copy_, backdrop_, backdrop_music_, wave_lines_, composite_, glare_source_,
        gaussian_, glare_level_, glare_apply_, quads_, glares_;
    std::array<gfx::TextureId, 12> day_{}, night_{};
    gfx::TextureId stripes_, fresnel_, encode_, iridescent_;
    gfx::TextureId back_, snapshot_, light_, glare_pre_, glare_sum_;
    struct Level {
        gfx::TextureId source, across, down;
        float width, height;
    };
    std::array<Level, GlareWeights::kLevels> levels_{};
};

}  // namespace custom_render
