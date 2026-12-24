#pragma once

#include "paf/export.h"

#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace paf {

inline constexpr int kSoundRate = 48000;

// A menu sound: one channel for both speakers, or left and right. Each channel
// is PlayStation ADPCM, in blocks of 16 bytes that hold 28 samples.
struct SoundClip {
    std::vector<std::vector<std::uint8_t>> channels;
};

// A longer sound that makes its samples as they are needed.
class SoundStream {
public:
    virtual ~SoundStream() = default;
    // Adds to interleaved samples. Runs on the audio thread.
    virtual void Mix(std::span<float> samples, int channels) = 0;
};

// Decodes and mixes everything that is heard.
// vsh.elf: Sound::Output, with the mixer at 0x440FCC and 0x441334.
class PAF_API SoundOutput {
public:
    // Null when there is no sound, as in the tests. Set once at startup.
    static SoundOutput* Current();
    static void SetCurrent(SoundOutput* output);

    // Turns menu sounds off and on. Calls nest. 0x42A21C.
    void Enable(bool enable);
    // 0x35DBC0. Playing a clip again cuts its previous copy short. With no free
    // voice, nothing is heard.
    void Play(std::shared_ptr<const SoundClip> clip, float volume);

    // The stream must be removed before it is destroyed. Enable does not affect it.
    void Add(SoundStream& stream);
    void Remove(SoundStream& stream);

    // Speakers: 2, or 6 in the order left, right, centre, low frequencies,
    // left surround, right surround. Set before the first sound.
    int channels() const { return channels_; }
    void SetChannels(int channels) { channels_ = channels; }

    // Replaces `samples` with the next ones, interleaved. Audio thread.
    void Mix(std::span<float> samples);

    int playing() const;  // voices in use

private:
    enum class State { Free, Playing, Releasing };
    struct Voice {
        State state = State::Free;
        std::shared_ptr<const SoundClip> clip;
        std::uint32_t serial = 0;  // order of starting
        std::size_t channel = 0;
        std::array<float, 2> gain{};
        std::size_t position = 0;  // of the next block
        std::array<std::int16_t, 28> samples{};
        std::size_t used = 28;
        std::array<int, 2> history{};
        int release = 0;  // samples since the release
    };
    static bool Decode(Voice& voice);
    static void Mix(Voice& voice, std::span<float> samples, int channels);
    void Start(Voice& voice, const std::shared_ptr<const SoundClip>& clip, std::size_t channel,
               float left, float right);

    mutable std::mutex mutex_;
    std::array<Voice, 8> voices_;
    std::vector<SoundStream*> streams_;
    std::uint32_t serial_ = 0;
    int disabled_ = 0;
    int channels_ = 2;
};

}  // namespace paf
