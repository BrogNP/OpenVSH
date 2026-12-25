#include "platform/crypto.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <bcrypt.h>

#include <algorithm>
#include <stdexcept>
#include <vector>

namespace platform {
namespace {

void Check(NTSTATUS status) {
    if (status < 0) throw std::runtime_error("Windows cannot decrypt the data");
}

class Aes {
public:
    Aes(std::span<const std::uint8_t> key, const wchar_t* mode) {
        Check(BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_AES_ALGORITHM, nullptr, 0));
        NTSTATUS status = BCryptSetProperty(
            algorithm_, BCRYPT_CHAINING_MODE,
            reinterpret_cast<PUCHAR>(const_cast<wchar_t*>(mode)),
            static_cast<ULONG>((std::char_traits<wchar_t>::length(mode) + 1) * sizeof(wchar_t)), 0);
        if (status >= 0) {
            status = BCryptGenerateSymmetricKey(algorithm_, &key_, nullptr, 0,
                                                const_cast<PUCHAR>(key.data()),
                                                static_cast<ULONG>(key.size()), 0);
        }
        if (status < 0) {
            BCryptCloseAlgorithmProvider(algorithm_, 0);
            Check(status);
        }
    }
    ~Aes() {
        BCryptDestroyKey(key_);
        BCryptCloseAlgorithmProvider(algorithm_, 0);
    }
    Aes(const Aes&) = delete;
    Aes& operator=(const Aes&) = delete;

    BCRYPT_KEY_HANDLE key() const { return key_; }

private:
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_KEY_HANDLE key_ = nullptr;
};

}  // namespace

void DecryptAes256Cbc(std::span<const std::uint8_t, 32> key, std::span<const std::uint8_t, 16> iv,
                      std::span<std::uint8_t> data) {
    const Aes aes(key, BCRYPT_CHAIN_MODE_CBC);
    std::array<std::uint8_t, 16> chain;
    std::ranges::copy(iv, chain.begin());
    const auto size = static_cast<ULONG>(data.size());
    ULONG written = 0;
    Check(BCryptDecrypt(aes.key(), data.data(), size, nullptr, chain.data(), 16, data.data(), size,
                        &written, 0));
}

void ApplyAes128Ctr(std::span<const std::uint8_t, 16> key, std::array<std::uint8_t, 16> counter,
                    std::span<std::uint8_t> data) {
    // Windows has no counter mode, so the counters are encrypted a batch at a time.
    const Aes aes(key, BCRYPT_CHAIN_MODE_ECB);
    std::vector<std::uint8_t> stream(64 * 1024);
    for (std::size_t at = 0; at < data.size(); at += stream.size()) {
        const std::size_t size = std::min(stream.size(), data.size() - at);
        const std::size_t whole = (size + 15) / 16 * 16;
        for (std::size_t block = 0; block < whole; block += 16) {
            std::ranges::copy(counter, stream.begin() + static_cast<std::ptrdiff_t>(block));
            for (std::size_t i = counter.size(); i-- > 0 && ++counter[i] == 0;) {
            }
        }
        ULONG written = 0;
        Check(BCryptEncrypt(aes.key(), stream.data(), static_cast<ULONG>(whole), nullptr, nullptr, 0,
                            stream.data(), static_cast<ULONG>(whole), &written, 0));
        for (std::size_t i = 0; i < size; ++i) data[at + i] ^= stream[i];
    }
}

std::array<std::uint8_t, 20> HmacSha1(std::span<const std::uint8_t> key,
                                      std::span<const std::uint8_t> data) {
    std::array<std::uint8_t, 20> hash{};
    Check(BCryptHash(BCRYPT_HMAC_SHA1_ALG_HANDLE, const_cast<PUCHAR>(key.data()),
                     static_cast<ULONG>(key.size()), const_cast<PUCHAR>(data.data()),
                     static_cast<ULONG>(data.size()), hash.data(),
                     static_cast<ULONG>(hash.size())));
    return hash;
}

}  // namespace platform
