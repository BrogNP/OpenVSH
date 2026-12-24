#pragma once

#include "paf/custom_render.h"

#include <cstdint>
#include <memory>
#include <span>

namespace raf {

// A scene that is playing. Main thread.
class Playback {
public:
    virtual ~Playback() = default;
    // Moves on by `seconds` and draws over what is there.
    virtual void Draw(paf::DrawContext& context, float seconds) = 0;
};

// What raf.sprx offers other modules, as interface 1 of the module. The
// firmware exports plain functions instead.
inline constexpr int kInterface = 1;
struct Interface {
    // Null, with the reason logged, if the scene cannot be played.
    std::unique_ptr<Playback> (*play)(std::span<const std::uint8_t> file, paf::DrawContext& context);
};

}  // namespace raf
