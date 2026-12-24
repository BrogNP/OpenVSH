#pragma once

#include <cstdint>
#include <memory>
#include <string>

namespace platform {

struct Extent {
    std::uint32_t width;
    std::uint32_t height;
};

class Window {
public:
    // Throws std::runtime_error if the window cannot be created.
    static std::unique_ptr<Window> Create(const std::string& title, Extent size);
    virtual ~Window() = default;

    // Handles waiting messages. False once the user has closed the window.
    virtual bool Pump() = 0;
    // Drawable size; zero while minimised.
    virtual Extent size() const = 0;
    // Held buttons as paf::pad bits, from the keyboard and the gamepad
    // in use.
    virtual std::uint32_t Buttons() = 0;
    virtual void* native_handle() const = 0;
};

}  // namespace platform
