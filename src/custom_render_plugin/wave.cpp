// Ported from Nagare (MIT, see NAGARE-LICENSE.txt). Addresses are in
// custom_render_plugin.sprx, or in spline.elf where it says so.
#include "custom_render_plugin/wave.h"

#include "custom_render_plugin/smooth.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>

namespace custom_render {
namespace {

constexpr int kN = Wave::kLines;
constexpr double kPi = std::numbers::pi;

// The bending lattice: 8 x 4 x 4 control points, with each side's ends repeated.
constexpr std::array<int, 3> kLattice{8, 4, 4};
constexpr int kPaddedX = 11, kPaddedYZ = 7;
struct Offset {
    double x, y, z;
};
using Lattice = std::array<Offset, kPaddedX * kPaddedYZ * kPaddedYZ>;

// The uniform cubic B-spline's weights at t, and their slopes.
std::array<double, 4> Basis(double t) {
    const double u = 1.0 - t;
    return {u * u * u / 6.0, (3.0 * t * t * t - 6.0 * t * t + 4.0) / 6.0,
            (-3.0 * t * t * t + 3.0 * t * t + 3.0 * t + 1.0) / 6.0, t * t * t / 6.0};
}
std::array<double, 4> BasisSlope(double t) {
    return {-(1.0 - t) * (1.0 - t) / 2.0, (3.0 * t * t - 4.0 * t) / 2.0,
            (-3.0 * t * t + 2.0 * t + 1.0) / 2.0, t * t / 2.0};
}

// How much a point's y and z are widened at this distance along its line. 0x4F814.
double Spread(double x, double param) {
    if (x < param) return 0.3;
    return 1.3 - std::cos((x - param) * kPi / 2.0) * (1.0 - Smoothstep(0.0, 5.0, x - param));
}

// ffd_shader1.fpo, then 0x4A848 and 0x47B1C.
Lattice BuildLattice(double t, const SceneSettings& s) {
    const double wobble = 0.24 * (std::sin(2.0 * t) + 3.0) * std::exp(-0.0001 * t);
    const double bump = 0.833333 * (std::sin(0.1 * t) + 0.2);
    std::array<std::array<Offset, 8>, 4> control;  // by z, then x; y changes nothing
    for (int k = 0; k < kLattice[2]; ++k) {
        const double z = static_cast<double>(k) / kLattice[2];
        for (int i = 0; i < kLattice[0]; ++i) {
            const double x = static_cast<double>(i) / kLattice[0];
            const double dx = 1.3 * x * x + 0.2 * x - 0.15;
            const double dy = wobble * (std::tanh(x - 0.5) + 1.0) *
                                  std::sin(7.85 * x - 2.5 * t - 1.25) +
                              std::sin(0.25 * t) / 2.0 +
                              std::exp(-50.0 * (x - bump) * (x - bump)) +
                              std::sin(t - 6.28 * z) / 8.0;
            control[k][i] = {dx * s[Param::FfdScale1X] + s[Param::FfdOffsetX],
                             dy * s[Param::FfdScale1Y] + s[Param::FfdOffsetY],
                             s[Param::FfdOffsetZ]};
        }
    }
    Lattice lattice;
    std::size_t at = 0;
    for (int k = 0; k < kPaddedYZ; ++k) {
        for (int j = 0; j < kPaddedYZ; ++j) {
            for (int i = 0; i < kPaddedX; ++i) {
                lattice[at++] = control[std::clamp(k - 1, 0, kLattice[2] - 1)]
                                       [std::clamp(i - 1, 0, kLattice[0] - 1)];
            }
        }
    }
    return lattice;
}

// spline.elf 0x3C68. The console divides with a reciprocal estimate that is
// about 1e-4 off, which this leaves out.
Offset Deform(const Offset& point, const Lattice& lattice, const SceneSettings& s) {
    const std::array<double, 3> u{
        (point.x - s[Param::FfdOffsetX]) / s[Param::FfdScale1X],
        (point.y - s[Param::FfdOffsetY]) / s[Param::FfdScale1Y],
        (point.z - s[Param::FfdOffsetZ]) / s[Param::FfdScale1Z]};
    std::array<std::array<double, 4>, 3> weights;
    std::array<int, 3> cell;
    for (int a = 0; a < 3; ++a) {
        const double at = std::clamp(u[a], 0.0, 0.999) * kLattice[a];
        cell[a] = static_cast<int>(at);
        weights[a] = Basis(at - cell[a]);
    }
    Offset d{};
    for (int c = 0; c < 4; ++c) {
        for (int b = 0; b < 4; ++b) {
            const double wbc = weights[1][b] * weights[2][c];
            const Offset* const row =
                &lattice[cell[0] +
                         kPaddedX * ((cell[1] + b) + kPaddedYZ * std::size_t(cell[2] + c))];
            for (int a = 0; a < 4; ++a) {
                const double w = weights[0][a] * wbc;
                d.x += w * row[a].x;
                d.y += w * row[a].y;
                d.z += w * row[a].z;
            }
        }
    }
    return {(u[0] + d.x) * s[Param::FfdScale2X], (u[1] + d.y) * s[Param::FfdScale2Y],
            (u[2] + d.z) * s[Param::FfdScale2Z]};
}

// Turns and moves the wave into place, then views it. Columns of clip = M p.
using Matrix = std::array<std::array<double, 4>, 4>;
Matrix PlaceWave(const SceneSettings& s, double aspect) {
    double x = s[Param::AngX], y = s[Param::AngY], z = s[Param::AngZ];
    const double length = std::sqrt(x * x + y * y + z * z);
    if (length != 0.0) {
        x /= length;
        y /= length;
        z /= length;
    }
    const double angle = s[Param::AngRot] * kPi / 180.0;
    const double c = std::cos(angle), sn = std::sin(angle), t = 1.0 - c;
    const std::array<std::array<double, 3>, 4> model{
        {{t * x * x + c, t * x * y + sn * z, t * x * z - sn * y},
         {t * x * y - sn * z, t * y * y + c, t * y * z + sn * x},
         {t * x * z + sn * y, t * y * z - sn * x, t * z * z + c},
         {s[Param::PosX], s[Param::PosY], s[Param::PosZ] - kEyeZ}}};
    const Projection p = SceneProjection(aspect);
    Matrix m;
    for (int i = 0; i < 4; ++i) {
        m[i] = {p.p00 * model[i][0], p.p11 * model[i][1],
                p.p22 * model[i][2] + (i == 3 ? p.p23 : 0.0), -model[i][2]};
    }
    return m;
}

float ReadFloat(std::span<const std::uint8_t> data, std::size_t at) {
    return std::bit_cast<float>(std::uint32_t{data[at]} << 24 | std::uint32_t{data[at + 1]} << 16 |
                                std::uint32_t{data[at + 2]} << 8 | data[at + 3]);
}

}  // namespace

Projection SceneProjection(double aspect) {
    constexpr double near_z = 0.1, far_z = 1000.0;
    const double f = 1.0 / std::tan(kFovY / 2.0);
    return {f / aspect, f, (far_z + near_z) / (near_z - far_z),
            2.0 * far_z * near_z / (near_z - far_z)};
}

float HashNoise(std::int32_t counter) {
    const auto n = static_cast<std::uint32_t>(counter);
    const std::uint32_t x = n << 13 ^ n;
    const std::uint32_t y = (x * (x * x * 15731u + 789221u) + 1376312589u) & 0x7FFFFFFFu;
    return 1.0f - static_cast<float>(y) / 1073741824.0f;
}

std::expected<Wave::Start, std::string> Wave::ReadStart(std::span<const std::uint8_t> data) {
    if (data.size() != kStartSize) return std::unexpected("the wave's start has the wrong size");
    Start start;
    std::size_t at = 0;
    for (auto* const points : {&start.positions, &start.velocities}) {
        for (Point& point : *points) {
            for (float& value : point) {
                value = ReadFloat(data, at);
                if (!std::isfinite(value) || std::abs(value) > 1000.0f) {
                    return std::unexpected("the wave's start is not what it should be");
                }
                at += 4;
            }
        }
    }
    return start;
}

Wave::Wave(const Start& start)
    : start_(start), mesh_(kMesh * kMesh), last_mesh_(kMesh * kMesh) {
    Reset();
}

void Wave::Reset() {
    p_ = before_ = start_.positions;
    v_ = start_.velocities;
    clock_ = smoothed_ = steps_due_ = 0.0;
    noise_ = 0;
    lattice_time_ = old_time_ = old_share_ = 0.0;
}

void Wave::SetClock(double value) {
    clock_ = value;
    old_time_ = lattice_time_;
    lattice_time_ = value;
    old_share_ = 1.0;
}

double Wave::CrossOver(double time, double seconds) {
    old_time_ += time - lattice_time_;
    lattice_time_ = time;
    if (old_share_ <= 0.0) return 0.0;
    const double weight = Smoothstep(0.0, 1.0, old_share_);
    old_share_ = std::max(old_share_ - 0.005 * seconds * 60.0, 0.0);
    return weight;
}

// A spring pulls both of its ends together.
void Wave::Pull(int i, int j, double rest, double tension) {
    std::array<double, 3> d;
    double length = 0.0;
    for (int a = 0; a < 3; ++a) {
        d[a] = static_cast<double>(p_[j][a]) - p_[i][a];
        length += d[a] * d[a];
    }
    length = std::sqrt(length);
    if (length == 0.0) return;
    const double force = (length - rest) * tension / length;
    for (int a = 0; a < 3; ++a) {
        v_[i][a] = static_cast<float>(v_[i][a] + d[a] * force);
        v_[j][a] = static_cast<float>(v_[j][a] - d[a] * force);
    }
}

void Wave::Step(const SceneSettings& s) {
    before_ = p_;
    const double timestep = s[Param::Timestep];
    const double dt = timestep * 0.0001;
    clock_ += dt;
    if (clock_ > 10.0) SetClock(0.0);

    const double rest = s[Param::Length], tension = s[Param::Tension];
    for (int r = 0; r < kN; ++r) {
        for (int c = 0; c < kN; ++c) {
            const int i = kN * r + c;
            if (c > 0) Pull(i, i - 1, rest, tension);
            if (c > 1) Pull(i, i - 2, rest * 2.0, tension * 10.0);
            if (r > 0) Pull(i, i - kN, rest, tension);
            if (r > 1) Pull(i, i - 2 * kN, rest * 2.0, tension * 10.0);
            for (float& v : v_[i]) {
                noise_ = static_cast<std::int32_t>(static_cast<std::uint32_t>(noise_) + 1);
                v = static_cast<float>(v + static_cast<double>(s[Param::Perturbation]) *
                                               HashNoise(noise_));
            }
        }
    }
    const double damping = s[Param::Damping] * timestep;
    for (int i = 0; i < kPoints; ++i) {
        for (int a = 0; a < 3; ++a) {
            p_[i][a] = static_cast<float>(p_[i][a] + v_[i][a] * dt);
            v_[i][a] = static_cast<float>(v_[i][a] - v_[i][a] * damping);
        }
    }

    // 0x4BCE4: one end of each line is pulled away, the other swings.
    smoothed_ += (clock_ - smoothed_) * 0.1;
    for (int r = 0; r < kN; ++r) {
        const double t = static_cast<double>(r) / kN + smoothed_;
        v_[kN * r][0] = static_cast<float>(v_[kN * r][0] + timestep * 0.02);
        const int end = kN * r + kN - 1;
        p_[end] = {0.0f, static_cast<float>(s[Param::EndY] * (0.5 * std::sin(11.0 * t) + 0.5)),
                   static_cast<float>(s[Param::EndZ] * 0.5 * (std::cos(15.0 * t) + 1.0))};
        v_[end] = {};
    }
}

void Wave::Advance(const SceneSettings& s, double seconds, double aspect) {
    // The lattice uses the clock as the frame begins.
    const double time = 10.0 * clock_;
    const double old = CrossOver(time, seconds);
    steps_due_ += seconds * 60.0;
    for (; steps_due_ > 1.0; steps_due_ -= 1.0) Step(s);

    Lattice lattice = BuildLattice(time, s);
    if (old > 0.0) {
        const Lattice other = BuildLattice(old_time_, s);
        for (std::size_t i = 0; i < lattice.size(); ++i) {
            lattice[i].x += (other[i].x - lattice[i].x) * old;
            lattice[i].y += (other[i].y - lattice[i].y) * old;
            lattice[i].z += (other[i].z - lattice[i].z) * old;
        }
    }

    const Matrix m = PlaceWave(s, aspect);
    std::array<Control, kPoints> control;
    for (int i = 0; i < kPoints; ++i) {
        const auto at = [&](int a) {
            return before_[i][a] + (static_cast<double>(p_[i][a]) - before_[i][a]) * steps_due_;
        };
        const double x = at(0);
        const double spread = Spread(x, s[Param::FfdParam1]);
        const Offset q = Deform({x, at(1) * spread, at(2) * spread}, lattice, s);
        const auto clip = [&](int r) {
            return m[0][r] * q.x + m[1][r] * q.y + m[2][r] * q.z + m[3][r];
        };
        control[i] = {clip(0), clip(1), clip(2), clip(3)};
    }
    std::swap(mesh_, last_mesh_);
    BuildSurface(control);
}

// spline.elf 0x45C0: a cubic B-spline surface, 16 spans of 8 vertices each way.
// Normals are the cross product of the two slopes, in clip space.
void Wave::BuildSurface(const std::array<Control, kPoints>& control) {
    static const auto weights = [] {
        std::array<std::pair<std::array<double, 4>, std::array<double, 4>>, 8> w;
        for (int j = 0; j < 8; ++j) {
            const double t = j * 16.0 / (kMesh - 1);
            w[j] = {Basis(t), BasisSlope(t)};
        }
        return w;
    }();
    struct Along {
        Control at;
        Offset slope;
    };
    std::vector<Along> rows(kN * kMesh);
    for (int r = 0; r < kN; ++r) {
        for (int ix = 0; ix < kMesh; ++ix) {
            const auto& [w, d] = weights[ix % 8];
            Along& out = rows[kMesh * r + ix];
            for (int b = 0; b < 4; ++b) {
                const Control& c = control[kN * r + ix / 8 + b];
                out.at.x += w[b] * c.x;
                out.at.y += w[b] * c.y;
                out.at.z += w[b] * c.z;
                out.at.w += w[b] * c.w;
                out.slope.x += d[b] * c.x;
                out.slope.y += d[b] * c.y;
                out.slope.z += d[b] * c.z;
            }
        }
    }
    for (int iy = 0; iy < kMesh; ++iy) {
        const auto& [w, d] = weights[iy % 8];
        for (int ix = 0; ix < kMesh; ++ix) {
            Control at{};
            Offset across{}, along{};
            for (int a = 0; a < 4; ++a) {
                const Along& row = rows[kMesh * (iy / 8 + a) + ix];
                at.x += w[a] * row.at.x;
                at.y += w[a] * row.at.y;
                at.z += w[a] * row.at.z;
                at.w += w[a] * row.at.w;
                across.x += d[a] * row.at.x;
                across.y += d[a] * row.at.y;
                across.z += d[a] * row.at.z;
                along.x += w[a] * row.slope.x;
                along.y += w[a] * row.slope.y;
                along.z += w[a] * row.slope.z;
            }
            Vertex& vertex = mesh_[kMesh * iy + ix];
            vertex.position = {static_cast<float>(at.x), static_cast<float>(at.y),
                               static_cast<float>(at.z), static_cast<float>(at.w)};
            vertex.normal = {static_cast<float>(across.y * along.z - across.z * along.y),
                             static_cast<float>(across.z * along.x - across.x * along.z),
                             static_cast<float>(across.x * along.y - across.y * along.x), 0.0f};
        }
    }
}

}  // namespace custom_render
