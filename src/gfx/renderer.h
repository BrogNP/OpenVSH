#pragma once

#include "platform/window.h"

#include <memory>

namespace gfx {

// Owns the Vulkan device and swapchain. It only clears the screen so far.
class Renderer {
public:
    // Throws std::runtime_error if Vulkan 1.3 is not available.
    explicit Renderer(platform::Window& window);
    ~Renderer();

    // Draws and presents one frame, waiting for vertical sync. False if there
    // was nothing to present, for example while minimised.
    bool Frame();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace gfx
