#pragma once

#include "paf/export.h"

#include <cstdint>

namespace vsh {

// Puts the XMB away, logs in this user instead of the present one and brings the XMB
// back. 0 only logs out. Does nothing while it is already at it, or without a shell.
// vsh.elf: vshmain_0xD609A2F6, 0xD826C.
PAF_API void Login(std::uint32_t user);

}  // namespace vsh
