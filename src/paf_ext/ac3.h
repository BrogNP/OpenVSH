#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace paf_ext {

// Decodes AC-3 as ATSC A/52 describes it, for the firmware's own sounds: 48 kHz,
// all channels at full rate. The console uses libac3dec.
class Ac3Decoder {
public:
    static constexpr int kBlocks = 6;
    static constexpr int kBlockSize = 256;
    static constexpr int kFrameSize = kBlocks * kBlockSize;
    static constexpr int kMaxChannels = 6;

    // Reads the first frame's header. The file must outlive the decoder.
    static std::expected<Ac3Decoder, std::string> Open(std::span<const std::uint8_t> file);
    ~Ac3Decoder();
    Ac3Decoder(Ac3Decoder&&) noexcept;
    Ac3Decoder& operator=(Ac3Decoder&&) noexcept;

    // Channels in the order left, right, centre, low frequencies, left surround,
    // right surround, without those the stream lacks.
    int channels() const;

    // The next kFrameSize samples, interleaved. False at the end of the file or
    // if the next frame is damaged.
    bool Decode(std::vector<float>& samples);

private:
    struct State;
    explicit Ac3Decoder(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

}  // namespace paf_ext
