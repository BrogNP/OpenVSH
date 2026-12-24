#pragma once

#include <functional>
#include <memory>
#include <span>

namespace platform {

// Plays through the system's default output, from a thread of its own.
class AudioOutput {
public:
    // Fills interleaved samples at 48 kHz.
    using Fill = std::function<void(std::span<float> samples)>;

    static std::unique_ptr<AudioOutput> Create();
    virtual ~AudioOutput() = default;

    // 6 if the output had at least that many speakers when created, or else 2.
    // The order is left, right, centre, low frequencies, left and right surround.
    virtual int channels() const = 0;
    // Without a working output the samples are asked for just the same, so that
    // sounds end when they should. Called once.
    virtual void Start(Fill fill) = 0;
};

}  // namespace platform
