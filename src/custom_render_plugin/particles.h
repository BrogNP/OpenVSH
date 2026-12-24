#pragma once
// Ported from Nagare (MIT, see NAGARE-LICENSE.txt), which traced it in 4.93.

#include "custom_render_plugin/scene_settings.h"
#include "custom_render_plugin/wave.h"

#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace custom_render {

// The sparkles: born on the wave, blown about by moving icons. The update is
// particles.elf 0x6ED0; the rest is custom_render_plugin's.
class Particles {
public:
    static constexpr int kPool = 2049;
    struct Record {  // what the shaders read
        std::array<float, 4> position;  // and opacity through its life
        std::array<float, 4> rotation;
    };
    enum class Direction { Left, Right, Up, Down };

    Particles();

    void Reset();
    // The focus moved a step in the menu: event 0, sub-event 9.
    void MenuStep(Direction direction) { pending_steps_.push_back(direction); }
    // An icon was drawn here, in normalised device coordinates with y up. `id`
    // tells icons apart. 0x2F90C.
    void IconAt(const SceneSettings& settings, const void* id, float x, float y, float aspect);

    // `wave` is the surface just built, `seconds` since the one before.
    void Advance(const SceneSettings& settings, const Wave& wave, double seconds, double aspect,
                 int output_height);

    std::span<const Record> records() const { return {records_.data(), live_}; }
    // The settings of the last step, with PARTICLES_SPE.mnu's offsets. 0x31F44.
    const SceneSettings& settings() const { return effective_; }

private:
    struct Particle {
        std::array<double, 3> position{};
        double life = -1.0;  // negative when the slot is free
        std::array<double, 3> velocity{};
        double aging = 0.0;
        std::array<double, 4> rotation{0.0, 0.0, 0.0, 1.0};
    };
    struct Cell {
        std::int8_t x, y, z;
    };
    struct Pick {
        int ix, iy;  // a vertex along a line, and the line
    };
    static constexpr int kGridWidth = 32, kGridHeight = 16;

    float Random() { return HashNoise(++random_); }
    float Uniform() { return (Random() + 1.0f) * 0.5f; }
    void Step(const Wave& wave, double seconds, double aspect);
    void DecayGrid();                              // 0x2C588
    void ReadMenu();                               // 0x2D02C and the spring in 0x31494
    void Emit(const Wave& wave, double seconds, double aspect);  // 0x30B80
    void Birth(const Pick& pick, const Wave& wave, double seconds, double aspect);
    void Update();
    std::array<double, 3> Flow(const std::array<double, 3>& position) const;

    std::vector<Particle> pool_;
    std::vector<int> free_;  // the last one is used first
    std::vector<Record> records_;
    std::size_t live_ = 0;
    SceneSettings effective_{};
    double steps_due_ = 0.0;

    std::array<Cell, kGridWidth * kGridHeight> grid_{};
    std::unordered_map<const void*, std::array<float, 2>> icons_;

    std::vector<Direction> pending_steps_;
    std::array<double, 2> turn_axis_{};
    double turn_speed_ = 0.0;
    std::array<double, 2> turn_{};  // this step's rotation, in radians about x and y
    double spring_ = 0.0, spring_speed_ = 0.0;
    double noise_scale_ = 0.0;

    std::int32_t random_ = 0;
    std::vector<Pick> picked_, due_;
    Pick sweep_{};
    int sweep_left_ = 0;
    unsigned frame_ = 0;
};

}  // namespace custom_render
