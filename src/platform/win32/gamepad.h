#pragma once

#include "paf/pad.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <memory>
#include <vector>

namespace platform {

// Every gamepad: Xbox ones through XInput, and Sony's, which XInput does not know,
// from their raw reports.
class Gamepads {
public:
    // Raw reports arrive as messages of this window.
    explicit Gamepads(HWND window);
    ~Gamepads();
    Gamepads(const Gamepads&) = delete;
    Gamepads& operator=(const Gamepads&) = delete;

    void OnInput(HRAWINPUT input);                       // WM_INPUT
    void OnDeviceChange(WPARAM change, HANDLE device);  // WM_INPUT_DEVICE_CHANGE

    // The held buttons of the one in use, as paf::pad bits.
    std::uint32_t Buttons();
    // Forgets what is held, for when reports stop.
    void Reset();

private:
    struct SonyPad;
    static std::unique_ptr<SonyPad> Open(HANDLE device);
    paf::PadState ReadXInput(DWORD slot);

    static constexpr DWORD kSlots = 4;
    std::array<std::chrono::steady_clock::time_point, kSlots> next_poll_{};
    std::vector<std::unique_ptr<SonyPad>> sony_;  // null where one was unplugged
    std::vector<HANDLE> ignored_;                // other devices
    paf::PadReader reader_;
};

}  // namespace platform
