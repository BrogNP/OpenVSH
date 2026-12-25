#pragma once

#include "basic_plugins/interface.h"
#include "paf/timer.h"
#include "paf/widget.h"

namespace vsh {

// Follows the colour of the system's panels, a second behind. 0x346D84.
class SystemColour {
public:
    SystemColour() : from_(Now()), to_(from_) {}

    void Update(const paf::FrameClock& clock) {
        if (const auto colour = Now(); colour != to_) {
            from_ = value();
            to_ = colour;
            mix_.Set(0.0f);
            mix_.MoveTo(1.0f, kFadeMs, clock, paf::Curve::Sine);
        }
        mix_.Update(clock);
    }
    basic_plugins::Colour value() const {
        basic_plugins::Colour colour;
        for (std::size_t i = 0; i < colour.size(); ++i) {
            colour[i] = from_[i] + (to_[i] - from_[i]) * mix_.value();
        }
        return colour;
    }

private:
    static constexpr float kFadeMs = 1000.0f;

    static basic_plugins::Colour Now() {
        const auto* const system = basic_plugins::System();
        return system ? system->colour() : basic_plugins::Colour{1.0f, 1.0f, 1.0f, 1.0f};
    }

    basic_plugins::Colour from_, to_;
    paf::AnimatedValue mix_{1.0f};  // between them
};

}  // namespace vsh
