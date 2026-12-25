#include "platform/console.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>

namespace platform {
namespace {

void Box(const std::string& text) {
    MessageBoxA(nullptr, text.c_str(), "OpenVSH", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
}

LONG WINAPI OnCrash(EXCEPTION_POINTERS* crash) {
    char text[128];
    std::snprintf(text, sizeof(text), "OpenVSH crashed (error 0x%08lX). See vsh.log.",
                  crash->ExceptionRecord->ExceptionCode);
    std::fprintf(stderr, "%s\n", text);
    Box(text);
    return EXCEPTION_EXECUTE_HANDLER;
}

// An exception that left a thread does not reach the filter above.
void OnTerminate() {
    std::fputs("terminated\n", stderr);
    Box("OpenVSH stopped because of an internal error. See vsh.log.");
    std::_Exit(3);
}

}  // namespace

void StartReporting(const std::filesystem::path& log) {
    if (GetConsoleWindow()) return;
    // A caller that redirected stderr keeps it.
    if (GetFileType(GetStdHandle(STD_ERROR_HANDLE)) == FILE_TYPE_UNKNOWN) {
        FILE* file = nullptr;
        if (_wfreopen_s(&file, log.c_str(), L"w", stderr) == 0) {
            std::setvbuf(stderr, nullptr, _IONBF, 0);
        }
    }
    SetUnhandledExceptionFilter(OnCrash);
    std::set_terminate(OnTerminate);
}

void ShowFatalError(const char* message) {
    if (!GetConsoleWindow()) {
        Box(message);
        return;
    }
    DWORD processes[2];
    if (GetConsoleProcessList(processes, 2) != 1) return;  // someone else's console
    std::fputs("\nPress Enter to close.\n", stderr);
    std::getchar();
}

}  // namespace platform
