// Ported from Nagare (MIT, see NAGARE-LICENSE.txt). Addresses are in
// custom_render_plugin.sprx, or in particles.elf where it says so.
//
// The controller's motion sensors, which can also stir the particles, are not
// ported: no input here has them, and the firmware skips such pads too.
#include "custom_render_plugin/particles.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <utility>

namespace custom_render {
namespace {

using Vec = std::array<double, 3>;
constexpr double kTau = 2.0 * std::numbers::pi;

// Particles outside this box die. 0x940B0.
constexpr Vec kBoundsMin{-10.0, -10.0, -12.0};
constexpr Vec kBoundsMax{10.0, 10.0, 7.0};
// The wind grid covers what the camera sees at a distance of 9.
constexpr double kGridSpanX = 15.9546, kGridSpanY = 8.97447;

double Length(const Vec& v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }

Vec Cross(const Vec& a, const Vec& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

// particles.elf 0x4978: one generator per axis, starting over every frame, so
// that a particle keeps nearly the same push from one frame to the next.
class TaskNoise {
public:
    double Next(int axis) {
        seeds_[axis] *= 16807;
        return std::bit_cast<float>(0x40000000 | seeds_[axis] >> 9) - 3.0f;
    }

private:
    std::array<std::uint32_t, 3> seeds_{0x98756161, 0x21324889, 0x82181158};
};

std::int8_t WindByte(float value) {
    return static_cast<std::int8_t>(std::clamp(value, -1.0f, 1.0f) * 127.0f);
}

// Where a vertex of the wave is in the world. 0x2D6E8.
Vec ToWorld(const Wave::Vertex& vertex, const Projection& p) {
    return {vertex.position[0] / p.p00, vertex.position[1] / p.p11, kEyeZ - vertex.position[3]};
}

}  // namespace

Particles::Particles() : records_(kPool) { Reset(); }

void Particles::Reset() {
    pool_.assign(kPool, {});
    free_.clear();
    for (int i = kPool; i-- > 0;) free_.push_back(i);
    picked_.clear();
    due_.clear();
    sweep_left_ = 0;
    live_ = 0;
}

void Particles::IconAt(const SceneSettings& s, const void* id, float x, float y, float aspect) {
    if (icons_.size() > 100) icons_.clear();
    const auto [found, is_new] = icons_.try_emplace(id, std::array{x, y});
    if (is_new) return;
    const auto [last_x, last_y] = std::exchange(found->second, {x, y});
    if (x == last_x && y == last_y) return;
    const int column = std::clamp(static_cast<int>((x + 1.0f) * 0.5f * kGridWidth), 0,
                                  kGridWidth - 1);
    const int row = std::clamp(static_cast<int>((y + 1.0f) * 0.5f * kGridHeight), 0,
                               kGridHeight - 1);
    const float wind = s[Param::IconWind] * 10.0f;
    grid_[row * kGridWidth + column] = {
        WindByte((x - last_x) * aspect * wind * s[Param::IconWindSclX]),
        WindByte((y - last_y) * wind * s[Param::IconWindSclY]), 0};
}

void Particles::DecayGrid() {
    for (Cell& cell : grid_) {
        for (std::int8_t* const value : {&cell.x, &cell.y, &cell.z}) {
            *value = WindByte(static_cast<float>(*value) / 127.0f * 0.98f);
        }
    }
}

void Particles::ReadMenu() {
    const SceneSettings& s = effective_;
    double kick = 0.0, noise_kick = 0.0;
    if (!pending_steps_.empty()) {
        const Direction direction = pending_steps_.front();
        pending_steps_.erase(pending_steps_.begin());
        const double dx = direction == Direction::Left    ? -1.0
                          : direction == Direction::Right ? 1.0
                                                          : 0.0;
        const double dy = direction == Direction::Up     ? 1.0
                          : direction == Direction::Down ? -1.0
                                                         : 0.0;
        turn_axis_ = {-dy * s[Param::DpadScaleY], dx * s[Param::DpadScaleX]};
        kick = 0.03;
        noise_kick = 0.04 * std::abs(dx * s[Param::DpadScaleX] - dy * s[Param::DpadScaleY]);
    }
    turn_speed_ = turn_speed_ * 0.98 + kick;
    const double rate = s[Param::DpadRotMax] * std::clamp(turn_speed_, 0.0, 1.0);
    turn_ = {turn_axis_[0] * rate, turn_axis_[1] * rate};

    spring_speed_ = 0.6 * spring_speed_ - 0.004 * spring_ + noise_kick;
    spring_ += spring_speed_;
    noise_scale_ = s[Param::BrownianScale] + std::clamp(spring_, 0.0, 1.0) * s[Param::UiBrownian];
}

void Particles::Advance(const SceneSettings& settings, const Wave& wave, double seconds,
                        double aspect, int output_height) {
    // Only What's New's board asks for the event's offsets, and it does not
    // exist yet. The others follow the output's height (0x1ACB4).
    const float small = output_height > 1079 ? 0.0f : output_height > 719 ? 0.5f : 1.0f;
    effective_ = settings;
    effective_[Param::SizeMiddle] += small * settings[Param::SpeSizeMiddle];
    effective_[Param::GlobalAlpha] =
        std::clamp(settings[Param::GlobalAlpha] + small * settings[Param::SpeGlobalAlpha], 0.0f,
                   1.0f);

    // The firmware takes one step per frame, at 60 frames a second.
    steps_due_ += seconds * 60.0;
    // After a long pause there is nothing to catch up on.
    steps_due_ = std::min(steps_due_, 4.0);
    for (; steps_due_ >= 1.0; steps_due_ -= 1.0) Step(wave, seconds, aspect);
}

void Particles::Step(const Wave& wave, double seconds, double aspect) {
    DecayGrid();
    ReadMenu();
    Emit(wave, seconds, aspect);
    Update();
}

void Particles::Emit(const Wave& wave, double seconds, double aspect) {
    const SceneSettings& s = effective_;
    constexpr int kLast = Wave::kMesh - 1;
    const auto random_vertex = [&] {
        const int ix = static_cast<int>(Uniform() * kLast);
        return Pick{ix, static_cast<int>(Uniform() * kLast)};
    };
    picked_.clear();
    // 0x2DDE4: a handful at once, on some frames.
    if (Uniform() < s[Param::EmitProb]) {
        const int count = static_cast<int>(s[Param::EmitPerFrame]);
        for (int i = 0; i < count; ++i) picked_.push_back(random_vertex());
    }
    // 0x2DBF4: now and then a run of neighbours along a line, every other frame.
    if (sweep_left_ == 0) {
        if (Uniform() < 0.06f) {
            sweep_ = random_vertex();
            sweep_left_ = static_cast<int>(Random() * 80.0f) + 100;
        }
    } else if (frame_ % 2 == 0) {
        if (sweep_.ix < Wave::kMesh) {
            picked_.push_back(sweep_);
            ++sweep_.ix;
            --sweep_left_;
        } else {
            sweep_left_ = 0;
        }
    }
    // Vertices picked in one frame give birth in the next.
    for (const Pick& pick : due_) Birth(pick, wave, seconds, aspect);
    std::swap(due_, picked_);
    ++frame_;
}

void Particles::Birth(const Pick& pick, const Wave& wave, double seconds, double aspect) {
    if (seconds <= 1e-4) return;
    const SceneSettings& s = effective_;
    const Projection projection = SceneProjection(aspect);
    const std::size_t index = static_cast<std::size_t>(Wave::kMesh) * pick.iy + pick.ix;
    const Vec at = ToWorld(wave.mesh()[index], projection);
    const Vec before = ToWorld(wave.last_mesh()[index], projection);
    // How far the vertex moves in a sixtieth of a second, over `delta time`.
    const double scale = 1.0 / (seconds * 60.0 * s[Param::DeltaTime]);
    Vec d{(at[0] - before[0]) * scale, (at[1] - before[1]) * scale, (at[2] - before[2]) * scale};
    const double v = Length(d);
    if (v < 0.0001) return;

    // A cone around the way the vertex moves, sometimes the opposite way.
    const double sign = Uniform() < s[Param::EmitNegProb] ? -1.0 : 1.0;
    for (double& x : d) x *= sign / v;
    const double from_x = d[2] * d[2] + d[1] * d[1];
    const double from_y = d[2] * d[2] + d[0] * d[0];
    const double from_z = d[1] * d[1] + d[0] * d[0];
    Vec t1 = from_x > from_y && from_x > from_z    ? Vec{0.0, d[2], -d[1]}
             : from_x > from_y || from_y <= from_z ? Vec{d[1], -d[0], 0.0}
                                                   : Vec{-d[2], 0.0, d[0]};
    const double length = Length(t1);
    for (double& x : t1) x /= length;
    const Vec t2 = Cross(d, t1);
    const double theta = Uniform() * s[Param::EmitConeAngle] * 0.0174533;
    const double phi = Uniform() * kTau;
    Vec direction;
    for (int a = 0; a < 3; ++a) {
        direction[a] = d[a] * std::cos(theta) +
                       (t1[a] * std::cos(phi) + t2[a] * std::sin(phi)) * std::sin(theta);
    }
    direction[2] *= s[Param::EmitVelZscale];
    const double speed =
        std::max(std::sqrt(v * s[Param::EmitVelMul] * (1.0 + s[Param::EmitVelVar] * Random())),
                 static_cast<double>(s[Param::EmitVelMin]));
    const double aging = std::max(
        0.001, static_cast<double>(s[Param::AgingSpeed]) *
                   (1.0 + s[Param::AgingVariance] * Random()));

    if (free_.empty()) return;
    Particle& particle = pool_[free_.back()];
    free_.pop_back();
    particle.position = at;
    particle.life = 0.0;
    particle.velocity = {direction[0] * speed, direction[1] * speed, direction[2] * speed};
    particle.aging = aging;
    // It keeps the rotation of the slot's last particle.
}

// particles.elf 0x68E0: the wind around a point, blended between cells.
std::array<double, 3> Particles::Flow(const Vec& position) const {
    const double u = (position[0] / kGridSpanX + 0.5) * kGridWidth - 0.5;
    const double v = (position[1] / kGridSpanY + 0.5) * kGridHeight - 0.5;
    const double x = std::floor(u), y = std::floor(v);
    const auto cell = [&](double cx, double cy) -> const Cell& {
        return grid_[static_cast<std::size_t>(std::clamp(cy, 0.0, kGridHeight - 1.0)) *
                         kGridWidth +
                     static_cast<std::size_t>(std::clamp(cx, 0.0, kGridWidth - 1.0))];
    };
    const Cell &a = cell(x, y), &b = cell(x + 1, y), &c = cell(x, y + 1), &d = cell(x + 1, y + 1);
    const auto blend = [&](std::int8_t Cell::*part) {
        return std::lerp(std::lerp(double(a.*part), double(b.*part), u - x),
                         std::lerp(double(c.*part), double(d.*part), u - x), v - y) /
               127.0;
    };
    return {blend(&Cell::x) * kGridSpanX, blend(&Cell::y) * kGridSpanY, blend(&Cell::z)};
}

// particles.elf 0x6ED0.
void Particles::Update() {
    const SceneSettings& s = effective_;
    const double dt = s[Param::DeltaTime], drag = s[Param::Friction];
    const double spin = 0.5 * s[Param::SpinTimeScale] / 60.0;
    Vec force{0.0, s[Param::Gravity], 0.0};
    const Vec wind{s[Param::WindDirX], s[Param::WindDirY], s[Param::WindDirZ]};
    if (const double length = Length(wind); length >= 0.0001) {
        const double scale = (s[Param::WindScale] + 10.0 * s[Param::WindScale10]) / length;
        for (int a = 0; a < 3; ++a) force[a] += wind[a] * scale;
    }

    // The field's turn about the origin; one below 1e-5 radians does nothing.
    std::array<Vec, 3> turn{{{1.0, 0.0, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}}};
    if (const double angle = std::hypot(turn_[0], turn_[1]); angle >= 1e-5) {
        const double x = turn_[0] / angle, y = turn_[1] / angle;
        const double c = std::cos(angle), sn = std::sin(angle), t = 1.0 - c;
        turn = {{{t * x * x + c, t * x * y, sn * y},
                 {t * x * y, t * y * y + c, -sn * x},
                 {-sn * y, sn * x, c}}};
    }

    TaskNoise noise;
    live_ = 0;
    for (int slot = 0; slot < kPool; ++slot) {
        Particle& particle = pool_[slot];
        if (particle.life < 0.0) continue;
        Vec& p = particle.position;
        Vec& v = particle.velocity;
        const Vec flow = Flow(p);
        const Vec start = p;
        bool alive = true;
        for (int a = 0; a < 3; ++a) {
            const double push = force[a] + flow[a] + noise.Next(a) * noise_scale_;
            v[a] += (turn[a][0] * start[0] + turn[a][1] * start[1] + turn[a][2] * start[2] -
                     start[a]) /
                    dt;
            v[a] += (push - drag * v[a]) * dt;
            p[a] += v[a] * dt;
            alive = alive && p[a] >= kBoundsMin[a] && p[a] <= kBoundsMax[a];
        }
        particle.life += particle.aging;
        if (!alive || particle.life >= 0.99999) {
            particle.life = -1.0;
            free_.push_back(slot);
            continue;
        }

        const double around = kTau * particle.life;
        const Vec w{std::sin(around * 0.37), std::cos(around * 0.17), std::cos(around * 0.31)};
        auto& q = particle.rotation;
        const std::array<double, 4> dq{w[0] * q[3] + w[1] * q[2] - w[2] * q[1],
                                       w[1] * q[3] + w[2] * q[0] - w[0] * q[2],
                                       w[2] * q[3] + w[0] * q[1] - w[1] * q[0],
                                       -(w[0] * q[0] + w[1] * q[1] + w[2] * q[2])};
        double norm = 0.0;
        for (int i = 0; i < 4; ++i) {
            q[i] += dq[i] * spin;
            norm += q[i] * q[i];
        }
        norm = std::sqrt(norm);
        for (double& part : q) part /= norm;

        const double opacity = std::min(particle.life, 0.02) * 50.0 *
                               (1.0 - std::max(particle.life - 0.94, 0.0) * 16.6667);
        records_[live_++] = {
            {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2]),
             static_cast<float>(opacity)},
            {static_cast<float>(q[0]), static_cast<float>(q[1]), static_cast<float>(q[2]),
             static_cast<float>(q[3])}};
    }
}

}  // namespace custom_render
