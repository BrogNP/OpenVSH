#pragma once

#include "gfx/draw_list.h"
#include "paf/export.h"
#include "platform/window.h"

#include <cstdint>
#include <memory>
#include <span>

namespace gfx {

// A plain rectangle on a 1920x1080 screen, y down, for debugging layout.
struct Marker {
    float x, y, width, height;
    float shade;  // grey level, 0 to 1
};

// Owns the Vulkan device and swapchain. Main thread only. Textures and
// pipelines live as long as the renderer.
class PAF_API Renderer {
public:
    // Throws std::runtime_error if Vulkan 1.3 is not available.
    explicit Renderer(platform::Window& window);
    ~Renderer();
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;

    // The one renderer, or null.
    static Renderer* Current();

    // `pixels` holds every level as tightly packed B, G, R, A, largest first.
    TextureId CreateTexture(std::uint32_t width, std::uint32_t height, std::uint32_t levels,
                            std::span<const std::uint8_t> pixels);
    // SPIR-V. Blends by source alpha.
    PipelineId CreatePipeline(std::span<const std::uint32_t> vertex,
                              std::span<const std::uint32_t> fragment);

    // Draws the first texture in a rectangle: see paf::DrawSprite.
    PipelineId SpritePipeline() const;

    // Draws and presents one frame, waiting for vertical sync. False if there
    // was nothing to present, for example while minimised.
    bool Frame(std::span<const Marker> markers = {}, const DrawList& draws = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace gfx
