#pragma once

namespace user {

// Interface 1 of the user_plugin view. Only its first entry exists so far.
inline constexpr int kInterface = 1;
inline constexpr int kCreate = 0x48;  // the command for a new user
struct Interface {
    void (*command)(int command);
};

}  // namespace user
