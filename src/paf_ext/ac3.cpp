// Section and table numbers are those of ATSC A/52.
#include "paf_ext/ac3.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace paf_ext {
namespace {

constexpr int kMaxFull = 5;     // full bandwidth channels
constexpr int kCoupling = 5;    // where the coupling channel is kept
constexpr int kLfe = 6;
constexpr int kCoefficients = 256;
constexpr int kBands = 50;

class BitReader {
public:
    explicit BitReader(std::span<const std::uint8_t> data) : data_(data) {}
    std::uint32_t Read(int count) {
        std::uint32_t value = 0;
        while (count-- > 0) {
            const std::size_t byte = at_ >> 3;
            if (byte >= data_.size()) throw std::runtime_error("frame too short");
            value = value << 1 | (data_[byte] >> (7 - (at_ & 7)) & 1);
            ++at_;
        }
        return value;
    }
    bool Flag() { return Read(1) != 0; }
    void Skip(std::size_t count) { at_ += count; }

private:
    std::span<const std::uint8_t> data_;
    std::size_t at_ = 0;
};

// 7.2.2
constexpr int kSlowDecay[] = {0x0F, 0x11, 0x13, 0x15};
constexpr int kFastDecay[] = {0x3F, 0x53, 0x67, 0x7B};
constexpr int kSlowGain[] = {0x540, 0x4D8, 0x478, 0x410};
constexpr int kDbPerBit[] = {0x000, 0x700, 0x900, 0xB00};
constexpr int kFloor[] = {0x2F0, 0x2B0, 0x270, 0x230, 0x1F0, 0x170, 0x0F0, -0x800};
constexpr int kFastGain[] = {0x080, 0x100, 0x180, 0x200, 0x280, 0x300, 0x380, 0x400};
constexpr int kHearing[kBands] = {  // table 7.15, 48 kHz
    0x4D0, 0x4D0, 0x440, 0x400, 0x3E0, 0x3C0, 0x3B0, 0x3B0, 0x3A0, 0x3A0, 0x3A0, 0x3A0, 0x3A0,
    0x390, 0x390, 0x390, 0x380, 0x380, 0x370, 0x370, 0x360, 0x360, 0x350, 0x350, 0x340, 0x340,
    0x330, 0x320, 0x310, 0x300, 0x2F0, 0x2F0, 0x2F0, 0x2F0, 0x300, 0x310, 0x340, 0x390, 0x3E0,
    0x420, 0x460, 0x490, 0x4A0, 0x460, 0x440, 0x440, 0x520, 0x800, 0x840, 0x840};
constexpr int kBandStart[kBands + 1] = {  // table 7.12
    0,  1,  2,  3,  4,  5,  6,  7,  8,  9,  10, 11, 12, 13,  14,  15,  16,
    17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 31, 34,  37,  40,  43,
    46, 49, 55, 61, 67, 73, 79, 85, 97, 109, 121, 133, 157, 181, 205, 229, 253};
constexpr std::uint8_t kLogAdd[256] = {  // table 7.14
    64, 63, 62, 61, 60, 59, 58, 57, 56, 55, 54, 53, 52, 52, 51, 50, 49, 48, 47, 47, 46, 45, 44, 44,
    43, 42, 41, 41, 40, 39, 38, 38, 37, 36, 36, 35, 35, 34, 33, 33, 32, 32, 31, 30, 30, 29, 29, 28,
    28, 27, 27, 26, 26, 25, 25, 24, 24, 23, 23, 22, 22, 21, 21, 21, 20, 20, 19, 19, 19, 18, 18, 18,
    17, 17, 17, 16, 16, 16, 15, 15, 15, 14, 14, 14, 13, 13, 13, 13, 12, 12, 12, 12, 11, 11, 11, 11,
    10, 10, 10, 10, 10, 9, 9, 9, 9, 9, 8, 8, 8, 8, 8, 8, 7, 7, 7, 7, 7, 7, 6, 6,
    6, 6, 6, 6, 6, 6, 5, 5, 5, 5, 5, 5, 5, 5, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4,
    4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 3, 2, 2, 2, 2, 2, 2, 2, 2, 2,
    2, 2, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr std::uint8_t kAllocation[64] = {  // table 7.16
    0, 1, 1, 1, 1, 1, 2, 2, 3, 3, 3, 4, 4, 5, 5, 6, 6, 6, 6, 7, 7, 7,
    7, 8, 8, 8, 8, 9, 9, 9, 9, 10, 10, 10, 10, 11, 11, 11, 11, 12, 12, 12, 12, 13,
    13, 13, 13, 14, 14, 14, 14, 14, 14, 14, 14, 15, 15, 15, 15, 15, 15, 15, 15, 15};

int BandOf(int bin) {
    return static_cast<int>(std::upper_bound(kBandStart, kBandStart + kBands + 1, bin) -
                            kBandStart) - 1;
}

struct Delta {
    int count = 0;
    std::array<int, 8> offset{}, length{}, amount{};
};

struct Allocation {
    int slow_decay = 0, fast_decay = 0, slow_gain = 0, db_per_bit = 0, floor = 0;
};

// 7.2.2.1 to 7.2.2.7.
void AllocateBits(const std::array<int, kCoefficients>& exponents, int start, int end, int snr,
                  int fast_gain, int fast_leak, int slow_leak, const Allocation& info,
                  const Delta& delta, bool lfe, std::array<std::uint8_t, kCoefficients>& bap) {
    std::array<int, kCoefficients> density{};
    std::array<int, kBands> band_density{}, excitation{}, mask{};
    for (int bin = start; bin < end; ++bin) density[bin] = 3072 - exponents[bin] * 128;

    const int first = BandOf(start);
    const int last = BandOf(end - 1) + 1;
    for (int band = first; band < last; ++band) {
        const int from = std::max(kBandStart[band], start);
        const int to = std::min(kBandStart[band + 1], end);
        int sum = density[from];
        for (int bin = from + 1; bin < to; ++bin) {
            const int index = std::min(std::abs(sum - density[bin]) >> 1, 255);
            sum = std::max(sum, density[bin]) + kLogAdd[index];
        }
        band_density[band] = sum;
    }

    int begin = first;
    int low = 0;
    const auto low_compensation = [&](int value, int now, int next, int band) {
        if (band < 7) {
            if (now + 256 == next) return 384;
            if (now > next) return std::max(0, value - 64);
        } else if (band < 20) {
            if (now + 256 == next) return 320;
            if (now > next) return std::max(0, value - 64);
        } else {
            return std::max(0, value - 128);
        }
        return value;
    };
    if (first == 0) {
        low = low_compensation(low, band_density[0], band_density[1], 0);
        excitation[0] = band_density[0] - fast_gain - low;
        low = low_compensation(low, band_density[1], band_density[2], 1);
        excitation[1] = band_density[1] - fast_gain - low;
        begin = 7;
        for (int band = 2; band < 7; ++band) {
            if (!(lfe && band == 6)) {
                low = low_compensation(low, band_density[band], band_density[band + 1], band);
            }
            fast_leak = band_density[band] - fast_gain;
            slow_leak = band_density[band] - info.slow_gain;
            excitation[band] = fast_leak - low;
            if (!(lfe && band == 6) && band_density[band] <= band_density[band + 1]) {
                begin = band + 1;
                break;
            }
        }
        for (int band = begin; band < std::min(last, 22); ++band) {
            if (!(lfe && band == 6)) {
                low = low_compensation(low, band_density[band], band_density[band + 1], band);
            }
            fast_leak = std::max(fast_leak - info.fast_decay, band_density[band] - fast_gain);
            slow_leak = std::max(slow_leak - info.slow_decay, band_density[band] - info.slow_gain);
            excitation[band] = std::max(fast_leak - low, slow_leak);
        }
        begin = 22;
    }
    for (int band = begin; band < last; ++band) {
        fast_leak = std::max(fast_leak - info.fast_decay, band_density[band] - fast_gain);
        slow_leak = std::max(slow_leak - info.slow_decay, band_density[band] - info.slow_gain);
        excitation[band] = std::max(fast_leak, slow_leak);
    }

    for (int band = first; band < last; ++band) {
        if (band_density[band] < info.db_per_bit) {
            excitation[band] += (info.db_per_bit - band_density[band]) >> 2;
        }
        mask[band] = std::max(excitation[band], kHearing[band]);
    }
    int band = 0;
    for (int i = 0; i < delta.count; ++i) {
        band += delta.offset[i];
        const int amount = delta.amount[i] >= 4 ? (delta.amount[i] - 3) * 128
                                                : (delta.amount[i] - 4) * 128;
        for (int k = 0; k < delta.length[i] && band < kBands; ++k) mask[band++] += amount;
    }

    for (int i = first; i < last; ++i) {
        const int level =
            (std::max(mask[i] - snr - info.floor, 0) & 0x1FE0) + info.floor;
        for (int bin = std::max(kBandStart[i], start); bin < std::min(kBandStart[i + 1], end);
             ++bin) {
            bap[bin] = kAllocation[std::clamp((density[bin] - level) >> 5, 0, 63)];
        }
    }
}

// 7.3.5. Three or two small values share one code.
class Mantissas {
public:
    Mantissas(BitReader& bits, std::uint32_t& noise) : bits_(bits), noise_(noise) {}

    float Read(int bap, bool dither) {
        switch (bap) {
            case 0: return dither ? Noise() : 0.0f;
            case 1: return Grouped(three_, 3, 3, 5);
            case 2: return Grouped(five_, 5, 3, 7);
            case 3: return Level(bits_.Read(3), 7);
            case 4: return Grouped(eleven_, 11, 2, 7);
            case 5: return Level(bits_.Read(4), 15);
            default: {
                const int size = bap < 14 ? bap - 1 : bap == 14 ? 14 : 16;
                const auto code = static_cast<std::int32_t>(bits_.Read(size) << (32 - size));
                return static_cast<float>(code) / 2147483648.0f;
            }
        }
    }

private:
    struct Group {
        std::array<int, 3> codes{};
        int left = 0;
    };
    static float Level(std::uint32_t code, int levels) {
        if (static_cast<int>(code) >= levels) throw std::runtime_error("bad mantissa");
        return static_cast<float>(2 * static_cast<int>(code) - (levels - 1)) /
               static_cast<float>(levels);
    }
    float Grouped(Group& group, int levels, int count, int size) {
        if (group.left == 0) {
            int code = static_cast<int>(bits_.Read(size));
            for (int i = 0; i < count; ++i) {
                group.codes[i] = code % levels;  // the last one is read first here
                code /= levels;
            }
            if (code) throw std::runtime_error("bad mantissa group");
            group.left = count;
        }
        return Level(static_cast<std::uint32_t>(group.codes[--group.left]), levels);
    }
    // 7.3.4: even noise within 0.707.
    float Noise() {
        noise_ = noise_ * 1664525u + 1013904223u;
        return static_cast<float>(static_cast<std::int32_t>(noise_)) / 2147483648.0f *
               std::numbers::sqrt2_v<float> * 0.5f;
    }

    BitReader& bits_;
    std::uint32_t& noise_;
    Group three_, five_, eleven_;
};

using Complex = std::complex<float>;

template <std::size_t N>
void Transform(std::array<Complex, N>& values) {
    static const auto turns = [] {
        std::array<Complex, N / 2> result;
        for (std::size_t i = 0; i < N / 2; ++i) {
            result[i] = Complex(std::polar(1.0, 2.0 * std::numbers::pi * static_cast<double>(i) /
                                                    static_cast<double>(N)));
        }
        return result;
    }();
    for (std::size_t i = 1, j = 0; i < N; ++i) {
        std::size_t bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(values[i], values[j]);
    }
    for (std::size_t size = 2; size <= N; size *= 2) {
        for (std::size_t from = 0; from < N; from += size) {
            for (std::size_t k = 0; k < size / 2; ++k) {
                const Complex a = values[from + k];
                const Complex& c = values[from + k + size / 2];
                const Complex& t = turns[k * (N / size)];
                const Complex b(c.real() * t.real() - c.imag() * t.imag(),
                                c.real() * t.imag() + c.imag() * t.real());
                values[from + k] = a + b;
                values[from + k + size / 2] = a - b;
            }
        }
    }
}

// The window of table 7.33: Kaiser-Bessel derived, alpha 5.
const std::array<float, 256>& Window() {
    static const auto window = [] {
        const auto bessel = [](double x) {
            double sum = 1.0, term = 1.0;
            for (int i = 1; i < 60; ++i) {
                term *= (x / 2.0 / i) * (x / 2.0 / i);
                sum += term;
            }
            return sum;
        };
        std::array<double, 257> sums;
        double sum = 0.0;
        for (int i = 0; i <= 256; ++i) {
            const double x = (i - 128) / 128.0;
            sums[i] = sum += bessel(5.0 * std::numbers::pi * std::sqrt(1.0 - x * x));
        }
        std::array<float, 256> result;
        for (int i = 0; i < 256; ++i) result[i] = static_cast<float>(std::sqrt(sums[i] / sum));
        return result;
    }();
    return window;
}

// 7.9.4.1 and 7.9.4.2, for one or two transforms. `N` is a quarter of the length
// for the long one and an eighth for each short one.
template <std::size_t N>
std::array<Complex, N> InverseTransform(const float* coefficients, std::size_t stride) {
    static const auto twiddle = [] {
        std::array<Complex, N> result;
        for (std::size_t k = 0; k < N; ++k) {
            const double angle = 2.0 * std::numbers::pi * static_cast<double>(8 * k + 1) /
                                 static_cast<double>(32 * N);
            result[k] = {static_cast<float>(-std::cos(angle)), static_cast<float>(-std::sin(angle))};
        }
        return result;
    }();
    const auto multiply = [](Complex a, Complex b) {
        return Complex(a.real() * b.real() - a.imag() * b.imag(),
                       a.real() * b.imag() + a.imag() * b.real());
    };
    std::array<Complex, N> values;
    for (std::size_t k = 0; k < N; ++k) {
        values[k] = multiply({coefficients[(2 * N - 2 * k - 1) * stride],
                              coefficients[2 * k * stride]}, twiddle[k]);
    }
    Transform(values);
    for (std::size_t n = 0; n < N; ++n) values[n] = multiply(values[n], twiddle[n]);
    return values;
}

void Synthesize(const std::array<float, kCoefficients>& coefficients, bool short_blocks,
                std::array<float, 256>& overlap, std::array<float, 256>& output) {
    const auto& w = Window();
    std::array<float, 512> x;
    if (short_blocks) {
        const auto a = InverseTransform<64>(coefficients.data(), 2);
        const auto b = InverseTransform<64>(coefficients.data() + 1, 2);
        for (std::size_t n = 0; n < 64; ++n) {
            x[2 * n] = -a[n].imag() * w[2 * n];
            x[2 * n + 1] = a[63 - n].real() * w[2 * n + 1];
            x[128 + 2 * n] = -a[n].real() * w[128 + 2 * n];
            x[129 + 2 * n] = a[63 - n].imag() * w[129 + 2 * n];
            x[256 + 2 * n] = -b[n].real() * w[255 - 2 * n];
            x[257 + 2 * n] = b[63 - n].imag() * w[254 - 2 * n];
            x[384 + 2 * n] = b[n].imag() * w[127 - 2 * n];
            x[385 + 2 * n] = -b[63 - n].real() * w[126 - 2 * n];
        }
    } else {
        const auto y = InverseTransform<128>(coefficients.data(), 1);
        for (std::size_t n = 0; n < 64; ++n) {
            x[2 * n] = -y[64 + n].imag() * w[2 * n];
            x[2 * n + 1] = y[63 - n].real() * w[2 * n + 1];
            x[128 + 2 * n] = -y[n].real() * w[128 + 2 * n];
            x[129 + 2 * n] = y[127 - n].imag() * w[129 + 2 * n];
            x[256 + 2 * n] = -y[64 + n].real() * w[255 - 2 * n];
            x[257 + 2 * n] = y[63 - n].imag() * w[254 - 2 * n];
            x[384 + 2 * n] = y[n].imag() * w[127 - 2 * n];
            x[385 + 2 * n] = -y[127 - n].real() * w[126 - 2 * n];
        }
    }
    for (std::size_t n = 0; n < 256; ++n) {
        output[n] = 2.0f * (x[n] + overlap[n]);
        overlap[n] = x[256 + n];
    }
}

struct Header {
    std::size_t size;  // of the frame, in bytes
    int mode;          // table 5.8
    int full;          // full bandwidth channels
    bool lfe;
};

constexpr int kChannelsOfMode[] = {2, 1, 2, 3, 3, 4, 4, 5};

// 5.3.1 and 5.3.2, up to the point where the audio blocks begin.
Header ReadHeader(BitReader& bits) {
    constexpr int kRates[] = {32,  40,  48,  56,  64,  80,  96,  112, 128, 160,
                              192, 224, 256, 320, 384, 448, 512, 576, 640};
    if (bits.Read(16) != 0x0B77) throw std::runtime_error("no AC-3 frame");
    bits.Skip(16);
    if (bits.Read(2) != 0) throw std::runtime_error("not 48 kHz");
    const std::uint32_t size_code = bits.Read(6);
    if (size_code >= 2 * std::size(kRates)) throw std::runtime_error("bad frame size");
    if (bits.Read(5) > 8) throw std::runtime_error("unsupported AC-3 version");
    bits.Skip(3);
    Header header{};
    header.size = static_cast<std::size_t>(kRates[size_code / 2]) * 4;
    header.mode = static_cast<int>(bits.Read(3));
    header.full = kChannelsOfMode[header.mode];
    if ((header.mode & 1) && header.mode != 1) bits.Skip(2);
    if (header.mode & 4) bits.Skip(2);
    if (header.mode == 2) bits.Skip(2);
    header.lfe = bits.Flag();
    for (int i = 0; i < (header.mode == 0 ? 2 : 1); ++i) {
        bits.Skip(5);  // dialogue level
        if (bits.Flag()) bits.Skip(8);
        if (bits.Flag()) bits.Skip(8);
        if (bits.Flag()) bits.Skip(7);
    }
    bits.Skip(2);
    if (bits.Flag()) bits.Skip(14);
    if (bits.Flag()) bits.Skip(14);
    if (bits.Flag()) bits.Skip((bits.Read(6) + 1) * std::size_t{8});
    return header;
}

}  // namespace

struct Ac3Decoder::State {
    std::span<const std::uint8_t> file;
    Header format{};
    std::array<std::array<float, 256>, kMaxFull + 2> overlap{};
    std::uint32_t noise = 1;

    // What carries over from one block to the next.
    struct Channel {
        std::array<int, kCoefficients> exponents{};
        std::array<std::uint8_t, kCoefficients> bap{};
        int end = 0;
        int fine_snr = 0, fast_gain = 0;
        bool coupled = false;
        std::array<float, 18> coupling{};
        Delta delta;
    };
    struct Frame {
        std::array<Channel, kMaxFull + 2> channels;
        bool coupling = false;
        std::array<bool, 18> joined{};  // a sub-band shares the previous one's band
        int coupling_begin = 0, coupling_end = 0, coupling_bands = 0;
        bool phase_flags = false;
        std::array<bool, 18> phase{};
        std::array<bool, 4> rematrix{};
        Allocation allocation;
        int coarse_snr = 0;
        int fast_leak = 0, slow_leak = 0;
        std::array<float, 2> range{1.0f, 1.0f};
    };

    using Output = std::array<std::array<float, 256>, kMaxFull + 2>;
    void ReadBlock(BitReader& bits, const Header& header, Frame& frame, Output& output);
};

namespace {

// 7.1.3
void ReadExponents(BitReader& bits, int strategy, int groups, int absolute, int* exponents) {
    const int repeat = strategy == 3 ? 4 : strategy;
    for (int group = 0; group < groups; ++group) {
        const int code = static_cast<int>(bits.Read(7));
        for (const int step : {code / 25, code % 25 / 5, code % 5}) {
            absolute += step - 2;
            if (absolute < 0 || absolute > 24) throw std::runtime_error("bad exponent");
            for (int i = 0; i < repeat; ++i) *exponents++ = absolute;
        }
    }
}

}  // namespace

// 5.3.3
void Ac3Decoder::State::ReadBlock(BitReader& bits, const Header& header, Frame& frame,
                                  Output& output) {
    auto& channels = frame.channels;
    const int full = header.full;
    std::array<bool, kMaxFull> short_blocks{}, dither{};
    for (int i = 0; i < full; ++i) short_blocks[i] = bits.Flag();
    for (int i = 0; i < full; ++i) dither[i] = bits.Flag();
    // 7.7.1
    for (int i = 0; i < (header.mode == 0 ? 2 : 1); ++i) {
        if (!bits.Flag()) continue;
        const int code = static_cast<int>(bits.Read(8));
        const int exponent = (code >> 5) - ((code & 0x80) ? 8 : 0);
        frame.range[i] = std::ldexp(static_cast<float>(32 | (code & 31)) / 64.0f, exponent + 1);
    }

    // 7.4
    if (bits.Flag()) {
        frame.coupling = bits.Flag();
        if (frame.coupling) {
            for (int i = 0; i < full; ++i) channels[i].coupled = bits.Flag();
            if (header.mode == 2) frame.phase_flags = bits.Flag();
            const int begin = static_cast<int>(bits.Read(4));
            const int end = static_cast<int>(bits.Read(4)) + 3;
            if (begin >= end) throw std::runtime_error("bad coupling range");
            frame.coupling_begin = 37 + 12 * begin;
            frame.coupling_end = 37 + 12 * end;
            frame.joined = {};
            frame.coupling_bands = end - begin;
            for (int i = 1; i < end - begin; ++i) {
                frame.joined[i] = bits.Flag();
                frame.coupling_bands -= frame.joined[i];
            }
        } else {
            for (Channel& channel : channels) channel.coupled = false;
            frame.phase_flags = false;
        }
    }
    if (frame.coupling) {
        bool any = false;
        for (int i = 0; i < full; ++i) {
            if (!channels[i].coupled || !bits.Flag()) continue;
            any = true;
            const int master = 3 * static_cast<int>(bits.Read(2));
            for (int band = 0; band < frame.coupling_bands; ++band) {
                const int exponent = static_cast<int>(bits.Read(4));
                const int mantissa = static_cast<int>(bits.Read(4));
                const float value = exponent == 15 ? static_cast<float>(mantissa) / 16.0f
                                                   : static_cast<float>(mantissa + 16) / 32.0f;
                channels[i].coupling[band] = std::ldexp(value, 3 - exponent - master);
            }
        }
        if (header.mode == 2 && frame.phase_flags && any) {
            for (int band = 0; band < frame.coupling_bands; ++band) frame.phase[band] = bits.Flag();
        }
    }

    // 7.5
    if (header.mode == 2 && bits.Flag()) {
        const int begin = frame.coupling_begin;
        const int count = !frame.coupling || begin > 61 ? 4 : begin > 37 ? 3 : 2;
        for (int i = 0; i < count; ++i) frame.rematrix[i] = bits.Flag();
    }

    // 7.1
    const int coupling_strategy = frame.coupling ? static_cast<int>(bits.Read(2)) : 0;
    std::array<int, kMaxFull> strategy{};
    for (int i = 0; i < full; ++i) strategy[i] = static_cast<int>(bits.Read(2));
    const int lfe_strategy = header.lfe ? static_cast<int>(bits.Read(1)) : 0;
    for (int i = 0; i < full; ++i) {
        if (!strategy[i]) continue;
        if (channels[i].coupled) {
            channels[i].end = frame.coupling_begin;
        } else {
            const int code = static_cast<int>(bits.Read(6));
            if (code > 60) throw std::runtime_error("bad bandwidth");
            channels[i].end = 73 + 3 * code;
        }
    }
    if (coupling_strategy) {
        const int size = 3 << (coupling_strategy - 1);
        const int absolute = static_cast<int>(bits.Read(4)) << 1;
        ReadExponents(bits, coupling_strategy,
                      (frame.coupling_end - frame.coupling_begin) / size, absolute,
                      &channels[kCoupling].exponents[frame.coupling_begin]);
    }
    for (int i = 0; i < full; ++i) {
        if (!strategy[i]) continue;
        const int size = 3 << (strategy[i] - 1);
        const int absolute = static_cast<int>(bits.Read(4));
        channels[i].exponents[0] = absolute;
        // The last group may run past the end, never past the array.
        std::array<int, kCoefficients + 16> read{};
        ReadExponents(bits, strategy[i], (channels[i].end - 1 + size - 3) / size, absolute,
                      read.data());
        std::copy_n(read.begin(), channels[i].end - 1, channels[i].exponents.begin() + 1);
        bits.Skip(2);  // gain range
    }
    if (lfe_strategy) {
        const int absolute = static_cast<int>(bits.Read(4));
        channels[kLfe].exponents[0] = absolute;
        channels[kLfe].end = 7;
        ReadExponents(bits, 1, 2, absolute, &channels[kLfe].exponents[1]);
    }

    // 7.2
    if (bits.Flag()) {
        frame.allocation.slow_decay = kSlowDecay[bits.Read(2)];
        frame.allocation.fast_decay = kFastDecay[bits.Read(2)];
        frame.allocation.slow_gain = kSlowGain[bits.Read(2)];
        frame.allocation.db_per_bit = kDbPerBit[bits.Read(2)];
        frame.allocation.floor = kFloor[bits.Read(3)];
    }
    const auto read_snr = [&](Channel& channel) {
        channel.fine_snr = static_cast<int>(bits.Read(4));
        channel.fast_gain = kFastGain[bits.Read(3)];
    };
    if (bits.Flag()) {
        frame.coarse_snr = static_cast<int>(bits.Read(6));
        if (frame.coupling) read_snr(channels[kCoupling]);
        for (int i = 0; i < full; ++i) read_snr(channels[i]);
        if (header.lfe) read_snr(channels[kLfe]);
    }
    if (frame.coupling && bits.Flag()) {
        frame.fast_leak = (static_cast<int>(bits.Read(3)) << 8) + 768;
        frame.slow_leak = (static_cast<int>(bits.Read(3)) << 8) + 768;
    }
    if (bits.Flag()) {
        std::array<int, kMaxFull + 1> use{};
        if (frame.coupling) use[kCoupling] = static_cast<int>(bits.Read(2));
        for (int i = 0; i < full; ++i) use[i] = static_cast<int>(bits.Read(2));
        const auto read = [&](int i) {
            Delta& delta = channels[i].delta;
            if (use[i] == 2) delta.count = 0;
            if (use[i] != 1) return;
            delta.count = static_cast<int>(bits.Read(3)) + 1;
            for (int k = 0; k < delta.count; ++k) {
                delta.offset[k] = static_cast<int>(bits.Read(5));
                delta.length[k] = static_cast<int>(bits.Read(4));
                delta.amount[k] = static_cast<int>(bits.Read(3));
            }
        };
        if (frame.coupling) read(kCoupling);
        for (int i = 0; i < full; ++i) read(i);
    }
    if (bits.Flag()) bits.Skip(bits.Read(9) * std::size_t{8});

    const auto allocate = [&](int i, int start, int end) {
        Channel& channel = channels[i];
        channel.bap.fill(0);
        if (end <= start) return;
        const int snr = (((frame.coarse_snr - 15) << 4) + channel.fine_snr) << 2;
        AllocateBits(channel.exponents, start, end, snr, channel.fast_gain, frame.fast_leak,
                     frame.slow_leak, frame.allocation, channel.delta, i == kLfe, channel.bap);
    };
    for (int i = 0; i < full; ++i) allocate(i, 0, channels[i].end);
    if (frame.coupling) allocate(kCoupling, frame.coupling_begin, frame.coupling_end);
    if (header.lfe) allocate(kLfe, 0, 7);

    // 7.3
    std::array<std::array<float, kCoefficients>, kMaxFull + 2> values{};
    Mantissas mantissas(bits, noise);
    bool have_coupling = false;
    for (int i = 0; i < full; ++i) {
        for (int bin = 0; bin < channels[i].end; ++bin) {
            values[i][bin] = std::ldexp(mantissas.Read(channels[i].bap[bin], dither[i]),
                                        -channels[i].exponents[bin]);
        }
        if (channels[i].coupled && !std::exchange(have_coupling, true)) {
            const Channel& coupling = channels[kCoupling];
            for (int bin = frame.coupling_begin; bin < frame.coupling_end; ++bin) {
                values[kCoupling][bin] =
                    std::ldexp(mantissas.Read(coupling.bap[bin], false), -coupling.exponents[bin]);
            }
        }
    }
    if (header.lfe) {
        for (int bin = 0; bin < 7; ++bin) {
            values[kLfe][bin] = std::ldexp(mantissas.Read(channels[kLfe].bap[bin], false),
                                           -channels[kLfe].exponents[bin]);
        }
    }

    // 7.4.3. Each channel gets noise of its own where nothing was coded.
    for (int i = 0; i < full; ++i) {
        if (!channels[i].coupled) continue;
        int band = -1;
        for (int sub = 0; frame.coupling_begin + 12 * sub < frame.coupling_end; ++sub) {
            if (!frame.joined[sub]) ++band;
            float scale = channels[i].coupling[band];
            if (i == 1 && frame.phase_flags && frame.phase[band]) scale = -scale;
            for (int k = 0; k < 12; ++k) {
                const int bin = frame.coupling_begin + 12 * sub + k;
                const float value =
                    channels[kCoupling].bap[bin]
                        ? values[kCoupling][bin]
                        : std::ldexp(mantissas.Read(0, dither[i]),
                                     -channels[kCoupling].exponents[bin]);
                values[i][bin] = value * scale;
            }
        }
    }
    if (header.mode == 2) {
        constexpr int kEdges[] = {13, 25, 37, 61, 253};
        const int limit = frame.coupling ? frame.coupling_begin
                                         : std::max(channels[0].end, channels[1].end);
        for (int i = 0; i < 4; ++i) {
            if (!frame.rematrix[i]) continue;
            for (int bin = kEdges[i]; bin < std::min(kEdges[i + 1], limit); ++bin) {
                const float sum = values[0][bin], difference = values[1][bin];
                values[0][bin] = sum + difference;
                values[1][bin] = sum - difference;
            }
        }
    }

    for (int i = 0; i < full + (header.lfe ? 1 : 0); ++i) {
        const int from = i < full ? i : kLfe;
        const float range = frame.range[header.mode == 0 && i == 1 ? 1 : 0];
        if (range != 1.0f) {
            for (float& value : values[from]) value *= range;
        }
        Synthesize(values[from], from != kLfe && short_blocks[from], overlap[from], output[from]);
    }
}

Ac3Decoder::Ac3Decoder(std::unique_ptr<State> state) : state_(std::move(state)) {}
Ac3Decoder::~Ac3Decoder() = default;
Ac3Decoder::Ac3Decoder(Ac3Decoder&&) noexcept = default;
Ac3Decoder& Ac3Decoder::operator=(Ac3Decoder&&) noexcept = default;

std::expected<Ac3Decoder, std::string> Ac3Decoder::Open(std::span<const std::uint8_t> file) try {
    auto state = std::make_unique<State>();
    state->file = file;
    BitReader bits(file);
    state->format = ReadHeader(bits);
    return Ac3Decoder(std::move(state));
} catch (const std::runtime_error& error) {
    return std::unexpected(std::string(error.what()));
}

int Ac3Decoder::channels() const { return state_->format.full + (state_->format.lfe ? 1 : 0); }

bool Ac3Decoder::Decode(std::vector<float>& samples) try {
    State& state = *state_;
    if (state.file.empty()) return false;
    BitReader header_bits(state.file);
    const Header header = ReadHeader(header_bits);
    if (header.mode != state.format.mode || header.lfe != state.format.lfe ||
        header.size > state.file.size()) {
        throw std::runtime_error("the format changed");
    }
    BitReader bits(state.file.first(header.size));
    ReadHeader(bits);

    // Table 5.8: which channel each output takes.
    std::array<int, kMaxChannels> order{};
    int count = 0;
    const bool centre = (header.mode & 1) && header.mode != 1;
    if (header.mode == 1) {
        order[count++] = 0;
    } else {
        order[count++] = 0;
        order[count++] = centre ? 2 : 1;
        if (centre) order[count++] = 1;
    }
    if (header.lfe) order[count++] = kLfe;
    for (int i = centre ? 3 : 2; i < header.full; ++i) order[count++] = i;

    samples.resize(std::size_t{kFrameSize} * static_cast<std::size_t>(count));
    auto frame = std::make_unique<State::Frame>();
    auto output = std::make_unique<State::Output>();
    for (int block = 0; block < kBlocks; ++block) {
        state.ReadBlock(bits, header, *frame, *output);
        for (int n = 0; n < kBlockSize; ++n) {
            for (int i = 0; i < count; ++i) {
                samples[static_cast<std::size_t>((block * kBlockSize + n) * count + i)] =
                    (*output)[order[i]][n];
            }
        }
    }
    state.file = state.file.subspan(header.size);
    return true;
} catch (const std::runtime_error&) {
    state_->file = {};
    return false;
}

}  // namespace paf_ext
