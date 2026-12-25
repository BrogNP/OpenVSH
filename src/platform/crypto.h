#pragma once

#include <array>
#include <cstdint>
#include <span>

// The system's own ciphers. All of these throw std::runtime_error.
namespace platform {

// In place. The size must be a multiple of 16.
void DecryptAes256Cbc(std::span<const std::uint8_t, 32> key, std::span<const std::uint8_t, 16> iv,
                      std::span<std::uint8_t> data);
// In place, counting up from `counter` as one big-endian number.
void ApplyAes128Ctr(std::span<const std::uint8_t, 16> key, std::array<std::uint8_t, 16> counter,
                    std::span<std::uint8_t> data);
std::array<std::uint8_t, 20> HmacSha1(std::span<const std::uint8_t> key,
                                      std::span<const std::uint8_t> data);

}  // namespace platform
