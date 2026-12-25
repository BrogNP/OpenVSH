#include "platform/window.h"

#include "paf/key_repeat.h"
#include "platform/win32/gamepad.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iterator>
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

bool IsArrow(int key) { return key >= VK_LEFT && key <= VK_DOWN; }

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

        const RECT place = Place(size);
        window_ = CreateWindowExW(0, wc.lpszClassName, std::filesystem::path(title).c_str(),
                                  WS_OVERLAPPEDWINDOW, place.left, place.top,
                                  place.right - place.left, place.bottom - place.top, nullptr,
                                  nullptr, instance, this);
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
        for (std::size_t i = 0; i < std::size(kKeys); ++i) {
            const bool held = (GetAsyncKeyState(kKeys[i].first) & 0x8000) != 0;
            // The key that ended the typing does not count until it is pressed again.
            // Typing takes the keys that make characters. The arrows still work.
            if (text_input_ && !IsArrow(kKeys[i].first)) {
                muted_[i] = held;
            } else if (!held) {
                muted_[i] = false;
            } else if (!muted_[i]) {
                buttons |= kKeys[i].second;
            }
        }
        return buttons | gamepads_->Buttons();
    }

    void SetTextInput(bool on) override {
        if (on && !text_input_) text_.clear();
        text_input_ = on;
    }

    std::u16string TakeText() override { return std::exchange(text_, {}); }

    void* native_handle() const override { return window_; }

private:
    // The window's outline in the middle of the main monitor, beside the taskbar.
    static RECT Place(Extent size) {
        MONITORINFO monitor{.cbSize = sizeof(monitor)};
        GetMonitorInfoW(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), &monitor);
        const RECT& room = monitor.rcWork;
        RECT frame{};
        AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForSystem());
        const LONG frame_width = frame.right - frame.left, frame_height = frame.bottom - frame.top;
        const double scale =
            std::min({1.0, static_cast<double>(room.right - room.left - frame_width) / size.width,
                      static_cast<double>(room.bottom - room.top - frame_height) / size.height});
        const LONG width = std::lround(size.width * scale) + frame_width;
        const LONG height = std::lround(size.height * scale) + frame_height;
        const LONG left = room.left + (room.right - room.left - width) / 2;
        const LONG top = room.top + (room.bottom - room.top - height) / 2;
        return {left, top, left + width, top + height};
    }

    void ToggleFullscreen() {
        const LONG_PTR style = GetWindowLongPtrW(window_, GWL_STYLE);
        if (fullscreen_) {
            fullscreen_ = false;
            SetWindowLongPtrW(window_, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
            SetWindowPlacement(window_, &windowed_);
            SetWindowPos(window_, nullptr, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
            return;
        }
        MONITORINFO monitor{.cbSize = sizeof(monitor)};
        if (!GetWindowPlacement(window_, &windowed_) ||
            !GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor)) {
            return;
        }
        fullscreen_ = true;
        const RECT& all = monitor.rcMonitor;
        SetWindowLongPtrW(window_, GWL_STYLE, style & ~WS_OVERLAPPEDWINDOW);
        SetWindowPos(window_, HWND_TOP, all.left, all.top, all.right - all.left,
                     all.bottom - all.top, SWP_FRAMECHANGED);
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
        if (self && message == WM_KEYDOWN && wparam == VK_F11) {
            const bool held_already = (lparam & (LPARAM{1} << 30)) != 0;
            if (!held_already) self->ToggleFullscreen();
            return 0;
        }
        if (self && message == WM_CHAR) {
            if (self->text_input_) self->text_ += static_cast<char16_t>(wparam);
            return 0;
        }
        // No pointer over a shell that fills the monitor.
        if (self && self->fullscreen_ && message == WM_SETCURSOR && LOWORD(lparam) == HTCLIENT) {
            SetCursor(nullptr);
            return TRUE;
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
    bool fullscreen_ = false;
    WINDOWPLACEMENT windowed_{.length = sizeof(WINDOWPLACEMENT)};  // to go back to
    std::optional<Gamepads> gamepads_;
    bool text_input_ = false;
    std::u16string text_;
    std::array<bool, std::size(kKeys)> muted_{};
};

}  // namespace

std::unique_ptr<Window> Window::Create(const std::string& title, Extent size) {
    return std::make_unique<Win32Window>(title, size);
}

}  // namespace platform
