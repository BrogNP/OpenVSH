#include "paf/sound.h"

#include <algorithm>

namespace paf {
namespace {

SoundOutput* g_output = nullptr;

constexpr std::size_t kBlockSize = 16;
constexpr int kReleaseSteps = 112;  // each lasts two samples

}  // namespace

SoundOutput* SoundOutput::Current() { return g_output; }
void SoundOutput::SetCurrent(SoundOutput* output) { g_output = output; }

void SoundOutput::Enable(bool enable) {
    const std::lock_guard lock(mutex_);
    if (!enable) {
        ++disabled_;
    } else if (disabled_ > 0) {
        --disabled_;
    }
}

void SoundOutput::Start(Voice& voice, const std::shared_ptr<const SoundClip>& clip,
                        std::size_t channel, float left, float right) {
    voice = {};
    voice.state = State::Playing;
    voice.clip = clip;
    voice.serial = serial_++;
    voice.channel = channel;
    voice.gain = {left, right};
}

void SoundOutput::Play(std::shared_ptr<const SoundClip> clip, float volume) {
    const std::lock_guard lock(mutex_);
    if (disabled_ > 0 || !clip || clip->channels.empty()) return;
    const bool stereo = clip->channels.size() > 1;
    // 0x42B858 and 0x42BAC0.
    const float gain = static_cast<float>((static_cast<int>(volume * 127.0f) << 12) / 0x7F) / 4096.0f;

    std::vector<Voice*> same, free;
    for (Voice& voice : voices_) {
        if (voice.state == State::Free) free.push_back(&voice);
        if (voice.state == State::Playing && voice.clip == clip) same.push_back(&voice);
    }
    std::ranges::sort(same, {}, &Voice::serial);
    // Two copies of a mono clip may sound together, but only one of a stereo clip.
    const std::size_t cut = stereo ? std::min<std::size_t>(same.size(), 2) : same.size() > 1 ? 1 : 0;
    for (std::size_t i = 0; i < cut; ++i) same[i]->state = State::Releasing;

    if (free.size() < (stereo ? 2u : 1u)) return;
    if (stereo) {
        Start(*free[0], clip, 0, gain, 0.0f);
        Start(*free[1], clip, 1, 0.0f, gain);
    } else {
        Start(*free[0], clip, 0, gain, gain);
    }
}

void SoundOutput::Add(SoundStream& stream) {
    const std::lock_guard lock(mutex_);
    streams_.push_back(&stream);
}

void SoundOutput::Remove(SoundStream& stream) {
    const std::lock_guard lock(mutex_);
    std::erase(streams_, &stream);
}

int SoundOutput::playing() const {
    const std::lock_guard lock(mutex_);
    return static_cast<int>(std::ranges::count_if(
        voices_, [](const Voice& voice) { return voice.state != State::Free; }));
}

// The next 28 samples. False once the clip has ended. 0x440FCC.
bool SoundOutput::Decode(Voice& voice) {
    constexpr int kFirst[] = {0, 60, 115, 98, 122};
    constexpr int kSecond[] = {0, 0, -52, -55, -60};
    const auto& data = voice.clip->channels[voice.channel];
    if (voice.position + kBlockSize > data.size()) return false;
    const std::uint8_t* const block = data.data() + voice.position;
    voice.position += kBlockSize;
    voice.used = 0;
    const int predictor = block[0] >> 4;
    const int shift = block[0] & 15;
    if (block[1] == 7 || predictor > 4) {  // the firmware checks only the first
        voice.samples = {};
        return true;
    }
    for (std::size_t i = 0; i < voice.samples.size(); ++i) {
        const std::uint32_t nibble = block[2 + i / 2] >> (i % 2 ? 4 : 0) & 15;
        const int residual = static_cast<std::int32_t>(nibble << 28) >> (shift + 10);
        const int sample = std::clamp((residual + voice.history[0] * kFirst[predictor] +
                                       voice.history[1] * kSecond[predictor]) >> 6,
                                      -32768, 32767);
        voice.history = {sample, voice.history[0]};
        voice.samples[i] = static_cast<std::int16_t>(sample);
    }
    return true;
}

void SoundOutput::Mix(Voice& voice, std::span<float> samples, int channels) {
    const auto step = static_cast<std::size_t>(channels);
    for (std::size_t at = 0; at + step <= samples.size(); at += step) {
        float level = 1.0f;
        if (voice.state == State::Releasing) {  // 0x4416E0
            const int left = kReleaseSteps - voice.release++ / 2;
            if (left <= 0) {
                voice = {};
                return;
            }
            level = static_cast<float>(left * 127 / kReleaseSteps) / 127.0f;
        }
        if (voice.used == voice.samples.size() && !Decode(voice)) {
            voice = {};
            return;
        }
        const float sample =
            std::max(static_cast<float>(voice.samples[voice.used++]) / 32767.0f, -1.0f) * level;
        samples[at] += sample * voice.gain[0];
        samples[at + 1] += sample * voice.gain[1];
    }
}

void SoundOutput::Mix(std::span<float> samples) {
    std::ranges::fill(samples, 0.0f);
    const std::lock_guard lock(mutex_);
    for (Voice& voice : voices_) {
        if (voice.state != State::Free) Mix(voice, samples, channels_);
    }
    for (SoundStream* const stream : streams_) stream->Mix(samples, channels_);
}

}  // namespace paf
