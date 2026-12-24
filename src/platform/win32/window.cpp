#include "platform/window.h"

#include "paf/key_repeat.h"
#include "platform/win32/gamepad.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <filesystem>
#include <optional>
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
        gamepads_.emplace(window_);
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
        if (GetForegroundWindow() != window_) {
            gamepads_->Reset();
            return 0;
        }
        std::uint32_t buttons = 0;
        for (const auto& [key, bit] : kKeys) {
            if (GetAsyncKeyState(key) & 0x8000) buttons |= bit;
        }
        return buttons | gamepads_->Buttons();
    }

    void* native_handle() const override { return window_; }

private:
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
        if (self && self->gamepads_) {
            if (message == WM_INPUT) {
                self->gamepads_->OnInput(reinterpret_cast<HRAWINPUT>(lparam));
            } else if (message == WM_INPUT_DEVICE_CHANGE) {
                self->gamepads_->OnDeviceChange(wparam, reinterpret_cast<HANDLE>(lparam));
            }
        }
        return DefWindowProcW(window, message, wparam, lparam);
    }

    HWND window_ = nullptr;
    bool closed_ = false;
    std::optional<Gamepads> gamepads_;
};

}  // namespace

std::unique_ptr<Window> Window::Create(const std::string& title, Extent size) {
    return std::make_unique<Win32Window>(title, size);
}

}  // namespace platform
