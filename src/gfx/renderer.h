#pragma once

#include "platform/window.h"

#include <memory>
#include <span>

namespace gfx {

// A plain rectangle on a 1920x1080 screen, y down, for debugging layout.
struct Marker {
    float x, y, width, height;
    float shade;  // grey level, 0 to 1
};

// Owns the Vulkan device and swapchain. It only draws markers so far.
class Renderer {
public:
    // Throws std::runtime_error if Vulkan 1.3 is not available.
    explicit Renderer(platform::Window& window);
    ~Renderer();

    // Draws and presents one frame, waiting for vertical sync. False if there
    // was nothing to present, for example while minimised.
    bool Frame(std::span<const Marker> markers = {});

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace gfx
