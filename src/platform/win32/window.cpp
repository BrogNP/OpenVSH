#include "platform/window.h"

#include "paf/key_repeat.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <xinput.h>

#include <chrono>
#include <filesystem>
#include <stdexcept>
#include <utility>

namespace platform {
namespace {

namespace pad = paf::pad;

// Cross confirms on western consoles, so Enter is Cross.
constexpr std::pair<int, std::uint32_t> kKeys[] = {
    {VK_UP, pad::Up},         {VK_DOWN, pad::Down},   {VK_LEFT, pad::Left},
    {VK_RIGHT, pad::Right},   {VK_RETURN, pad::Cross}, {VK_BACK, pad::Circle},
    {VK_ESCAPE, pad::Circle}, {VK_TAB, pad::Triangle}, {VK_SPACE, pad::Square},
};
constexpr std::pair<int, std::uint32_t> kPad[] = {
    {XINPUT_GAMEPAD_DPAD_UP, pad::Up},       {XINPUT_GAMEPAD_DPAD_DOWN, pad::Down},
    {XINPUT_GAMEPAD_DPAD_LEFT, pad::Left},   {XINPUT_GAMEPAD_DPAD_RIGHT, pad::Right},
    {XINPUT_GAMEPAD_A, pad::Cross},          {XINPUT_GAMEPAD_B, pad::Circle},
    {XINPUT_GAMEPAD_X, pad::Square},         {XINPUT_GAMEPAD_Y, pad::Triangle},
    {XINPUT_GAMEPAD_START, pad::Start},      {XINPUT_GAMEPAD_BACK, pad::Select},
    {XINPUT_GAMEPAD_LEFT_SHOULDER, pad::L1}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, pad::R1},
    {XINPUT_GAMEPAD_LEFT_THUMB, pad::L3},    {XINPUT_GAMEPAD_RIGHT_THUMB, pad::R3},
};

class Win32Window final : public Window {
public:
    Win32Window(const std::string& title, Extent size) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = L"OpenVSH";
        RegisterClassExW(&wc);

        RECT rect{0, 0, static_cast<LONG>(size.width), static_cast<LONG>(size.height)};
        AdjustWindowRect(&rect, WS_OVERLAPPEDWINDOW, FALSE);
        window_ = CreateWindowExW(0, wc.lpszClassName, std::filesystem::path(title).c_str(),
                                  WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT,
                                  rect.right - rect.left, rect.bottom - rect.top, nullptr, nullptr,
                                  instance, this);
        if (!window_) throw std::runtime_error("cannot create the window");
        ShowWindow(window_, SW_SHOW);
    }
    ~Win32Window() override {
        if (window_) DestroyWindow(window_);
    }

    bool Pump() override {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return !closed_;
    }

    Extent size() const override {
        RECT rect{};
        GetClientRect(window_, &rect);
        return {static_cast<std::uint32_t>(rect.right), static_cast<std::uint32_t>(rect.bottom)};
    }

    std::uint32_t Buttons() override {
        if (GetForegroundWindow() != window_) return 0;
        std::uint32_t buttons = 0;
        for (const auto& [key, bit] : kKeys) {
            if (GetAsyncKeyState(key) & 0x8000) buttons |= bit;
        }
        return buttons | GamepadButtons();
    }

    void* native_handle() const override { return window_; }

private:
    std::uint32_t GamepadButtons() {
        // Polling an empty XInput slot is slow, so retry once a second.
        const auto now = std::chrono::steady_clock::now();
        if (now < next_gamepad_poll_) return 0;
        XINPUT_STATE state{};
        if (XInputGetState(0, &state) != ERROR_SUCCESS) {
            next_gamepad_poll_ = now + std::chrono::seconds(1);
            return 0;
        }
        std::uint32_t buttons = 0;
        for (const auto& [button, bit] : kPad) {
            if (state.Gamepad.wButtons & button) buttons |= bit;
        }
        if (state.Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) buttons |= pad::L2;
        if (state.Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) buttons |= pad::R2;
        return buttons;
    }

    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            SetWindowLongPtrW(window, GWLP_USERDATA,
                              reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* self = reinterpret_cast<Win32Window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (message == WM_CLOSE && self) {
            self->closed_ = true;
            return 0;
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    HWND window_ = nullptr;
    bool closed_ = false;
    std::chrono::steady_clock::time_point next_gamepad_poll_{};
};

}  // namespace

std::unique_ptr<Window> Window::Create(const std::string& title, Extent size) {
    return std::make_unique<Win32Window>(title, size);
}

}  // namespace platform
