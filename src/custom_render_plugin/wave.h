#pragma once
// Ported from Nagare (MIT, see NAGARE-LICENSE.txt), which traced it in 4.93.

#include "custom_render_plugin/scene_settings.h"

#include <array>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace custom_render {

// The scene's camera looks down -z from (0, 0, 2).
struct Projection {
    double p00, p11, p22, p23;  // clip = (p00 x, p11 y, p22 z + p23, -z)
};
inline constexpr double kEyeZ = 2.0;
inline constexpr double kFovY = 0.925025;
Projection SceneProjection(double aspect);

// The wave: a sheet of springs, bent by a lattice and drawn as a smooth surface.
class Wave {
public:
    static constexpr int kLines = 19;  // and points on each
    static constexpr int kPoints = kLines * kLines;
    static constexpr int kMesh = 128;  // vertices along both sides of the surface
    struct Vertex {
        std::array<float, 4> position;  // clip space, OpenGL conventions
        std::array<float, 4> normal;
    };
    using Point = std::array<float, 3>;

    // Where the lines begin: 361 positions, then 361 velocities, as big-endian
    // floats. The firmware keeps them in custom_render_plugin.sprx at 0x97C18.
    struct Start {
        std::array<Point, kPoints> positions, velocities;
    };
    static constexpr std::size_t kStartSize = kPoints * 2 * 12;
    static std::expected<Start, std::string> ReadStart(std::span<const std::uint8_t> data);

    explicit Wave(const Start& start);

    void Reset();  // 0x4E624
    void Advance(const SceneSettings& settings, double seconds, double aspect);

    // This frame's surface and the last one's: kMesh lines of kMesh vertices.
    std::span<const Vertex> mesh() const { return mesh_; }
    std::span<const Vertex> last_mesh() const { return last_mesh_; }
    // The points as the simulation holds them, line by line from the loose end.
    std::span<const Point> points() const { return p_; }

private:
    struct Control {
        double x, y, z, w;
    };

    void SetClock(double value);                          // 0x4B6A4
    double CrossOver(double time, double seconds);        // 0x4A220
    void Step(const SceneSettings& settings);             // 0x4BED0
    void Pull(int i, int j, double rest, double tension);
    void BuildSurface(const std::array<Control, kPoints>& control);

    Start start_;
    std::array<Point, kPoints> p_{}, before_{}, v_{};
    double clock_ = 0.0;
    double smoothed_ = 0.0;
    std::int32_t noise_ = 0;
    double steps_due_ = 0.0;
    // The lattice jumps when the clock wraps, so the old one fades out.
    double lattice_time_ = 0.0;
    double old_time_ = 0.0;
    double old_share_ = 0.0;
    std::vector<Vertex> mesh_, last_mesh_;
};

// The firmware's random numbers: a counter through an integer hash, in (-1, 1].
// 0x4AB04, and qgl_base's export 2E67E2D8.
float HashNoise(std::int32_t n);

}  // namespace custom_render
