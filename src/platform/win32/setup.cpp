#include "platform/setup.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <optional>
#include <stdexcept>
#include <string>
#include <thread>

// The current look of buttons and progress bars.
#pragma comment(linker, "\"/manifestdependency:type='win32' " \
    "name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' " \
    "publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace platform {
namespace {

constexpr UINT kProgressed = WM_APP;  // packages done, their number
constexpr UINT kFinished = WM_APP + 1;  // whether it worked, std::wstring* if not
constexpr int kChooseUpdate = 100;
constexpr int kWidth = 460, kHeight = 210;  // of the inside, at 96 DPI

std::wstring Widen(const char* text) {
    const int size = MultiByteToWideChar(CP_ACP, 0, text, -1, nullptr, 0);
    if (size <= 1) return {};
    std::wstring wide(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_ACP, 0, text, -1, wide.data(), size);
    wide.pop_back();  // the terminator
    return wide;
}

class SetupWindow {
public:
    explicit SetupWindow(const FirmwareInstall& install) : install_(install) {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        const INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_PROGRESS_CLASS};
        InitCommonControlsEx(&controls);
        dpi_ = GetDpiForSystem();
        const HINSTANCE instance = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = Proc;
        wc.hInstance = instance;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
        wc.lpszClassName = L"OpenVSHSetup";
        RegisterClassExW(&wc);

        constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
        RECT place{0, 0, Scale(kWidth), Scale(kHeight)};
        AdjustWindowRectExForDpi(&place, kStyle, FALSE, 0, dpi_);
        window_ = CreateWindowExW(0, wc.lpszClassName, L"OpenVSH setup", kStyle, CW_USEDEFAULT,
                                  CW_USEDEFAULT, place.right - place.left,
                                  place.bottom - place.top, nullptr, nullptr, instance, this);
        if (!window_) throw std::runtime_error("cannot create the setup window");

        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi_);
        font_ = CreateFontIndirectW(&metrics.lfMessageFont);

        Add(L"STATIC",
            L"OpenVSH needs the PS3 system software, version 4.93.\n\n"
            L"Choose your PS3UPDAT.PUP, or drop it on this window.",
            SS_LEFT, 20, 16, 420, 60, 0);
        update_button_ = Add(L"BUTTON", L"Choose PS3UPDAT.PUP...", WS_TABSTOP | BS_DEFPUSHBUTTON,
                             20, 88, 180, 30, kChooseUpdate);
        bar_ = Add(PROGRESS_CLASSW, L"", 0, 20, 132, 420, 16, 0);
        status_ = Add(L"STATIC", L"", SS_LEFT, 20, 158, 420, 40, 0);
        DragAcceptFiles(window_, TRUE);
        ShowWindow(window_, SW_SHOW);
    }

    ~SetupWindow() {
        if (worker_.joinable()) worker_.join();
        if (window_) DestroyWindow(window_);
        if (font_) DeleteObject(font_);
    }

    SetupWindow(const SetupWindow&) = delete;
    SetupWindow& operator=(const SetupWindow&) = delete;

    bool Run() {
        MSG message;
        while (!result_ && GetMessageW(&message, nullptr, 0, 0) > 0) {
            if (IsDialogMessageW(window_, &message)) continue;  // Tab and Enter
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return result_.value_or(false);
    }

private:
    int Scale(int value) const { return MulDiv(value, static_cast<int>(dpi_), 96); }

    HWND Add(const wchar_t* kind, const wchar_t* text, DWORD style, int x, int y, int width,
             int height, int id) {
        const HWND control = CreateWindowExW(
            0, kind, text, WS_CHILD | WS_VISIBLE | style, Scale(x), Scale(y), Scale(width),
            Scale(height), window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
            GetModuleHandleW(nullptr), nullptr);
        SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        return control;
    }

    // Empty if cancelled.
    std::filesystem::path Ask() const {
        wchar_t file[32768] = L"";
        OPENFILENAMEW open{};
        open.lStructSize = sizeof(open);
        open.hwndOwner = window_;
        open.lpstrFilter = L"PS3 update (*.PUP)\0*.PUP\0All files\0*.*\0";
        open.lpstrFile = file;
        open.nMaxFile = static_cast<DWORD>(std::size(file));
        open.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
        return GetOpenFileNameW(&open) ? std::filesystem::path(file) : std::filesystem::path();
    }

    void Say(const std::wstring& text) { SetWindowTextW(status_, text.c_str()); }

    void SetBusy(bool busy) {
        busy_ = busy;
        EnableWindow(update_button_, !busy);
    }

    void Install(const std::filesystem::path& update) {
        if (busy_) return;
        if (worker_.joinable()) worker_.join();
        SetBusy(true);
        SendMessageW(bar_, PBM_SETPOS, 0, 0);
        Say(L"Reading the update...");
        worker_ = std::thread([this, window = window_, update] {
            try {
                install_(update, [window](int done, int count) {
                    PostMessageW(window, kProgressed, static_cast<WPARAM>(done), count);
                });
                PostMessageW(window, kFinished, TRUE, 0);
            } catch (const std::exception& error) {
                auto* text = new std::wstring(Widen(error.what()));
                PostMessageW(window, kFinished, FALSE, reinterpret_cast<LPARAM>(text));
            }
        });
    }

    LRESULT Handle(UINT message, WPARAM wparam, LPARAM lparam) {
        switch (message) {
            case WM_COMMAND:
                if (LOWORD(wparam) == kChooseUpdate) {
                    const auto update = Ask();
                    if (!update.empty()) Install(update);
                }
                return 0;
            case WM_DROPFILES: {
                const auto drop = reinterpret_cast<HDROP>(wparam);
                wchar_t file[32768] = L"";
                const UINT length =
                    DragQueryFileW(drop, 0, file, static_cast<UINT>(std::size(file)));
                DragFinish(drop);
                if (length > 0) Install(file);
                return 0;
            }
            case kProgressed:
                SendMessageW(bar_, PBM_SETRANGE32, 0, lparam);
                SendMessageW(bar_, PBM_SETPOS, wparam, 0);
                Say(L"Installing: " + std::to_wstring(wparam) + L" of " + std::to_wstring(lparam) +
                    L" packages");
                return 0;
            case kFinished:
                if (wparam) {
                    result_ = true;
                } else {
                    auto* text = reinterpret_cast<std::wstring*>(lparam);
                    Say(*text);
                    delete text;
                    SetBusy(false);
                }
                return 0;
            case WM_CTLCOLORSTATIC:
                SetBkMode(reinterpret_cast<HDC>(wparam), TRANSPARENT);
                return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
            case WM_CLOSE:
                if (busy_) {
                    Say(L"Still installing. The window closes by itself when it is done.");
                } else {
                    result_ = false;
                }
                return 0;
            default:
                return DefWindowProcW(window_, message, wparam, lparam);
        }
    }

    static LRESULT CALLBACK Proc(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
        if (message == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
            auto* self = static_cast<SetupWindow*>(create->lpCreateParams);
            self->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<SetupWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        return self ? self->Handle(message, wparam, lparam)
                    : DefWindowProcW(window, message, wparam, lparam);
    }

    const FirmwareInstall& install_;
    UINT dpi_ = 96;
    HWND window_ = nullptr;
    HWND update_button_ = nullptr;
    HWND bar_ = nullptr;
    HWND status_ = nullptr;
    HFONT font_ = nullptr;
    std::thread worker_;
    bool busy_ = false;
    std::optional<bool> result_;
};

}  // namespace

bool RunFirmwareSetup(const FirmwareInstall& install) { return SetupWindow(install).Run(); }

}  // namespace platform
