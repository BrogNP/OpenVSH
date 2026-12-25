#pragma once

#include "gfx/draw_list.h"
#include "paf/export.h"
#include "platform/window.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace gfx {

// A plain rectangle on a 1920x1080 screen, y down, for debugging layout.
struct Marker {
    float x, y, width, height;
    float shade;  // grey level, 0 to 1
};

// A part of the window, in pixels.
struct Area {
    std::int32_t x = 0, y = 0;
    std::uint32_t width = 0, height = 0;
    bool operator==(const Area&) const = default;
};

// The largest 16:9 part in the middle of a window, the shape of every screen here.
constexpr Area WideArea(platform::Extent window) {
    // Rounded; a window that is only a pixel off is filled.
    std::uint32_t width = (window.height * 16 + 4) / 9, height = (window.width * 9 + 8) / 16;
    if (width + 1 >= window.width) width = window.width;
    if (height + 1 >= window.height) height = window.height;
    return {static_cast<std::int32_t>((window.width - width) / 2),
            static_cast<std::int32_t>((window.height - height) / 2), width, height};
}

enum class Format { Bgra8, Rgba16F };

enum class Blend {
    None,   // replaces what is there
    Alpha,  // by the source's alpha
    Add,    // one, one
    Subtract,  // what is there minus the source's colour; keeps the alpha
    Soften,    // the same, but less where it is bright: d - s * (1 - d)
};

// Owns the Vulkan device and swapchain. Main thread only. Targets and pipelines
// live as long as the renderer.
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
    // Frees a texture once the frames that may still use it are done. Its id can then
    // be given out again.
    void ReleaseTexture(TextureId texture);
    // A texture that draws can go to. It starts transparent black.
    TextureId CreateTarget(Format format, std::uint32_t width, std::uint32_t height);
    // The same, always as large as the output. Its contents last one frame.
    TextureId CreateScreenTarget(Format format);
    // SPIR-V, for targets of one format. The screen is Bgra8.
    PipelineId CreatePipeline(std::span<const std::uint32_t> vertex,
                              std::span<const std::uint32_t> fragment,
                              Blend blend = Blend::Alpha, Format target = Format::Bgra8);

    // Draws the first texture in a rectangle: see paf::DrawSprite.
    PipelineId SpritePipeline() const;
    // The same with Blend::Subtract.
    PipelineId SubtractPipeline() const;
    PipelineId SoftenPipeline() const;

    // Draws and presents one frame, waiting for vertical sync. False if there
    // was nothing to present, for example while minimised.
    bool Frame(std::span<const Marker> markers = {}, const DrawList& draws = {});

    // Shows the screen in a part of the window instead of all of it, with one colour
    // around it. The screen then has that part's size.
    void SetScreenArea(std::optional<Area> area, std::array<float, 3> around = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace gfx
