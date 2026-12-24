#include "platform/win32/gamepad.h"

#include "paf/key_repeat.h"
#include "paf/log.h"

#include <xinput.h>
// After windows.h.
#include <hidsdi.h>

#include <algorithm>
#include <utility>

namespace platform {
namespace {

namespace pad = paf::pad;

constexpr std::pair<int, std::uint32_t> kXInputButtons[] = {
    {XINPUT_GAMEPAD_DPAD_UP, pad::Up},       {XINPUT_GAMEPAD_DPAD_DOWN, pad::Down},
    {XINPUT_GAMEPAD_DPAD_LEFT, pad::Left},   {XINPUT_GAMEPAD_DPAD_RIGHT, pad::Right},
    {XINPUT_GAMEPAD_A, pad::Cross},          {XINPUT_GAMEPAD_B, pad::Circle},
    {XINPUT_GAMEPAD_X, pad::Square},         {XINPUT_GAMEPAD_Y, pad::Triangle},
    {XINPUT_GAMEPAD_START, pad::Start},      {XINPUT_GAMEPAD_BACK, pad::Select},
    {XINPUT_GAMEPAD_LEFT_SHOULDER, pad::L1}, {XINPUT_GAMEPAD_RIGHT_SHOULDER, pad::R1},
    {XINPUT_GAMEPAD_LEFT_THUMB, pad::L3},    {XINPUT_GAMEPAD_RIGHT_THUMB, pad::R3},
};

// DualShock 4 (two models) and DualSense (two models). They number their buttons
// the same way, from 1.
constexpr DWORD kSony = 0x054C;
constexpr DWORD kSonyPads[] = {0x05C4, 0x09CC, 0x0CE6, 0x0DF2};
constexpr std::uint32_t kSonyButtons[] = {
    pad::Square, pad::Cross, pad::Circle, pad::Triangle, pad::L1, pad::R1,
    pad::L2,     pad::R2,    pad::Select, pad::Start,    pad::L3, pad::R3,
};
// The directional buttons are one number, clockwise from up.
constexpr std::uint32_t kHat[] = {
    pad::Up,   pad::Up | pad::Right,  pad::Right, pad::Down | pad::Right,
    pad::Down, pad::Down | pad::Left, pad::Left,  pad::Up | pad::Left,
};

constexpr USHORT kJoystick = 4, kGamepad = 5;

}  // namespace

struct Gamepads::SonyPad {
    HANDLE device;
    std::vector<std::byte> description;  // for the HidP functions
    paf::PadState state;

    PHIDP_PREPARSED_DATA preparsed() {
        return reinterpret_cast<PHIDP_PREPARSED_DATA>(description.data());
    }
};

Gamepads::Gamepads(HWND window) {
    RAWINPUTDEVICE devices[] = {
        {HID_USAGE_PAGE_GENERIC, kJoystick, RIDEV_DEVNOTIFY, window},
        {HID_USAGE_PAGE_GENERIC, kGamepad, RIDEV_DEVNOTIFY, window},
    };
    if (!RegisterRawInputDevices(devices, static_cast<UINT>(std::size(devices)),
                                 sizeof(RAWINPUTDEVICE))) {
        paf::Log("gamepads: PlayStation gamepads are not available ({})", GetLastError());
    }
}

Gamepads::~Gamepads() = default;

std::unique_ptr<Gamepads::SonyPad> Gamepads::Open(HANDLE device) {
    RID_DEVICE_INFO info{.cbSize = sizeof(info)};
    UINT size = sizeof(info);
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1) ||
        info.dwType != RIM_TYPEHID || info.hid.dwVendorId != kSony ||
        std::ranges::find(kSonyPads, info.hid.dwProductId) == std::end(kSonyPads)) {
        return nullptr;
    }
    size = 0;
    GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, nullptr, &size);
    auto opened = std::make_unique<SonyPad>(device, std::vector<std::byte>(size));
    if (size == 0 || GetRawInputDeviceInfoW(device, RIDI_PREPARSEDDATA, opened->description.data(),
                                            &size) == static_cast<UINT>(-1)) {
        return nullptr;
    }
    paf::Log("gamepads: found a PlayStation gamepad ({:04x})", info.hid.dwProductId);
    return opened;
}

void Gamepads::OnDeviceChange(WPARAM change, HANDLE device) {
    // A handle can come back for another device.
    std::erase(ignored_, device);
    if (change == GIDC_REMOVAL) {
        for (auto& pad : sony_) {
            if (pad && pad->device == device) pad.reset();
        }
    }
}

void Gamepads::OnInput(HRAWINPUT input) {
    UINT size = 0;
    GetRawInputData(input, RID_INPUT, nullptr, &size, sizeof(RAWINPUTHEADER));
    // Through 64-bit words, for the alignment of RAWINPUT.
    std::vector<std::uint64_t> buffer((size + 7) / 8);
    if (size == 0 || GetRawInputData(input, RID_INPUT, buffer.data(), &size,
                                     sizeof(RAWINPUTHEADER)) != size) {
        return;
    }
    RAWINPUT& raw = *reinterpret_cast<RAWINPUT*>(buffer.data());
    const HANDLE device = raw.header.hDevice;
    if (raw.header.dwType != RIM_TYPEHID || raw.data.hid.dwCount == 0) return;
    if (std::ranges::contains(ignored_, device)) return;

    auto found = std::ranges::find_if(
        sony_, [&](const auto& pad) { return pad && pad->device == device; });
    if (found == sony_.end()) {
        auto opened = Open(device);
        if (!opened) {
            ignored_.push_back(device);
            return;
        }
        // Gamepads keep their places, which PadReader goes by.
        found = std::ranges::find(sony_, nullptr);
        if (found == sony_.end()) found = sony_.insert(sony_.end(), nullptr);
        *found = std::move(opened);
    }
    SonyPad& pad = **found;

    // Several reports may have come at once; the last is the newest.
    const ULONG length = raw.data.hid.dwSizeHid;
    auto* const report =
        reinterpret_cast<PCHAR>(raw.data.hid.bRawData + length * (raw.data.hid.dwCount - 1));
    const auto value = [&](USAGE usage, ULONG& result) {
        return HidP_GetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC, 0, usage, &result,
                                  pad.preparsed(), report, length) == HIDP_STATUS_SUCCESS;
    };
    ULONG x = 0, y = 0;
    if (!value(HID_USAGE_GENERIC_X, x) || !value(HID_USAGE_GENERIC_Y, y)) return;
    paf::PadState state{.stick_x = static_cast<int>(x & 0xFF) - 128,
                        .stick_y = static_cast<int>(y & 0xFF) - 128};

    USAGE usages[32];
    ULONG count = static_cast<ULONG>(std::size(usages));
    if (HidP_GetUsages(HidP_Input, HID_USAGE_PAGE_BUTTON, 0, usages, &count, pad.preparsed(),
                       report, length) == HIDP_STATUS_SUCCESS) {
        for (ULONG i = 0; i < count; ++i) {
            const std::size_t button = usages[i] - std::size_t{1};
            if (button < std::size(kSonyButtons)) state.buttons |= kSonyButtons[button];
        }
    }
    ULONG hat = 0;
    if (value(HID_USAGE_GENERIC_HATSWITCH, hat) && hat < std::size(kHat)) {
        state.buttons |= kHat[hat];
    }
    pad.state = state;
}

paf::PadState Gamepads::ReadXInput(DWORD slot) {
    // Polling an empty slot is slow, so retry once a second.
    const auto now = std::chrono::steady_clock::now();
    if (now < next_poll_[slot]) return {};
    XINPUT_STATE input{};
    if (XInputGetState(slot, &input) != ERROR_SUCCESS) {
        next_poll_[slot] = now + std::chrono::seconds(1);
        return {};
    }
    const XINPUT_GAMEPAD& gamepad = input.Gamepad;
    // 16 bits with y up, to 8 bits with y down.
    paf::PadState state{.stick_x = gamepad.sThumbLX >> 8, .stick_y = ~(gamepad.sThumbLY >> 8)};
    for (const auto& [button, bit] : kXInputButtons) {
        if (gamepad.wButtons & button) state.buttons |= bit;
    }
    if (gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) state.buttons |= pad::L2;
    if (gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) state.buttons |= pad::R2;
    return state;
}

std::uint32_t Gamepads::Buttons() {
    std::vector<paf::PadState> states;
    for (DWORD slot = 0; slot < kSlots; ++slot) states.push_back(ReadXInput(slot));
    for (const auto& pad : sony_) states.push_back(pad ? pad->state : paf::PadState{});
    return reader_.Update(states);
}

void Gamepads::Reset() {
    for (const auto& pad : sony_) {
        if (pad) pad->state = {};
    }
    reader_ = {};
}

}  // namespace platform
