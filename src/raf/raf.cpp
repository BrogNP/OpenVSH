// raf.sprx: plays RAF scenes, of which the firmware has one, the boot logo.
#include "gfx/renderer.h"
#include "paf/log.h"
#include "paf/module.h"
#include "raf/interface.h"
#include "raf/player.h"

#include "sce01_frag.h"
#include "sce01_vert.h"

#include <map>
#include <stdexcept>
#include <utility>

namespace {

using raf::Vec2;
using raf::Vec3;
using raf::Vec4;

// Matches shaders/sce01.glsl.
struct Constants {
    std::array<Vec4, 3> clip, world;
    std::array<Vec4, 3> uv;
    Vec4 eye, normal, light, light_color, attenuation, ambient;  // alpha in normal.w
};

Vec4 Pack(const Vec3& v, float w = 0.0f) { return {v[0], v[1], v[2], w}; }

class ScenePlayback : public raf::Playback {
public:
    ScenePlayback(gfx::Renderer& renderer, raf::Player player)
        : renderer_(renderer),
          player_(std::move(player)),
          pipeline_(renderer.CreatePipeline(sce01_vert, sce01_frag)) {}

    void Draw(paf::DrawContext& context, float seconds) override try {
        if (failed_) return;
        const raf::Frame frame = player_.FrameAt(time_, context.width, context.height);
        time_ += seconds;
        for (const raf::Plane& plane : frame.planes) {
            Constants constants{};
            constants.clip = plane.clip;
            for (int i = 0; i < 3; ++i) {
                constants.world[i] = Pack(plane.world[i]);
                constants.uv[i] = {plane.uv[i][0], plane.uv[i][1], 0.0f, 0.0f};
            }
            constants.eye = Pack(frame.eye);
            constants.normal = Pack(plane.normal, plane.alpha);
            constants.light = Pack(frame.light);
            constants.light_color = Pack(frame.color);
            constants.attenuation = Pack(frame.attenuation);
            constants.ambient = Pack(frame.ambient);
            gfx::Draw draw{.pipeline = pipeline_};
            draw.textures[0] = Texture(plane.texture, plane.level);
            draw.SetConstants(constants);
            context.list.push_back(draw);
        }
    } catch (const std::runtime_error& error) {
        paf::Log("raf: {}", error.what());
        failed_ = true;
    }

private:
    // Uploaded on first use: a screen of one height only ever needs one level.
    gfx::TextureId Texture(std::size_t texture, std::size_t level) {
        const auto key = std::pair(texture, level);
        if (const auto found = textures_.find(key); found != textures_.end()) return found->second;
        const raf::Level& source = player_.scene().textures[texture][level];
        std::vector<std::uint8_t> pixels;
        pixels.reserve(source.texels.size() * 4);
        for (const std::uint8_t texel : source.texels) pixels.insert(pixels.end(), 4, texel);
        return textures_[key] = renderer_.CreateTexture(source.width, source.height, 1, pixels);
    }

    gfx::Renderer& renderer_;
    raf::Player player_;
    gfx::PipelineId pipeline_;
    std::map<std::pair<std::size_t, std::size_t>, gfx::TextureId> textures_;
    double time_ = 0.0;
    bool failed_ = false;
};

std::unique_ptr<raf::Playback> Play(std::span<const std::uint8_t> file, paf::DrawContext& context) {
    gfx::Renderer* const renderer = gfx::Renderer::Current();
    if (!renderer) return nullptr;
    try {
        return std::make_unique<ScenePlayback>(
            *renderer, raf::Player(raf::Scene::Read(file), {static_cast<float>(context.width),
                                                            static_cast<float>(context.height)}));
    } catch (const std::runtime_error& error) {
        paf::Log("raf: {}", error.what());
        return nullptr;
    }
}

raf::Interface g_interface{.play = Play};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(raf::kInterface, &g_interface);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
