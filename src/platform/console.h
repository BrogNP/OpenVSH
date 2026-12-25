#pragma once

#include <filesystem>

namespace platform {

// For a program started without a console, as release builds are: sends stderr to
// `log`, and shows crashes in a message box. Call before anything is logged.
void StartReporting(const std::filesystem::path& log);

// Tells the user why the program is ending: in a message box if there is no console,
// else waiting for Enter when the console would close with the program.
void ShowFatalError(const char* message);

}  // namespace platform
