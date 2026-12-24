#pragma once

#include "raf/scene.h"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace raf {

// raf.sprx's INTERPOLATION_BEZIER, 0x14228, for the numbers x1, y1, x2, y2. The
// console reads x2 where y2 belongs, so y2 has no effect. That is kept.
float Bezier(float t, const Vec4& points);

// One plane to draw. A point (a, b) of it, each 0 to 1, is
// value[0] + a * value[1] + b * value[2].
struct Plane {
    std::size_t actor, texture, level;
    std::array<Vec4, 3> clip;  // y up
    std::array<Vec3, 3> world;
    std::array<Vec2, 3> uv;
    Vec3 normal;
    float alpha;
};

struct Frame {
    std::vector<Plane> planes;
    Vec3 eye{}, light{}, color{}, attenuation{1.0f, 0.0f, 0.0f}, ambient{};
};

// Runs a scene's script and moves what it moves. Everything here throws
// std::runtime_error if the script does something the interpreter lacks.
class Player {
public:
    Player(Scene scene, Vec2 resolution);

    const Scene& scene() const { return scene_; }
    // `seconds` counts from the start and must not go back.
    Frame FrameAt(double seconds, std::uint32_t width, std::uint32_t height);
    // Whether a timer or a movement is still to come.
    bool Playing(double seconds) const;

private:
    enum class Host { Actor, Camera, Light, System, Timers, Timer, ActorClass, CameraClass,
                      LightClass, TimerClass };
    struct Object {
        Host host;
        std::size_t index = 0;
        bool operator==(const Object&) const = default;
    };
    struct Null {};
    struct Text { std::size_t index; };
    struct Method { std::size_t name; };
    struct Function { std::size_t at, locals; };
    struct Global { std::size_t index; };
    struct Local { std::size_t index; };
    using Numbers = std::vector<float>;
    // monostate is undefined.
    using Value = std::variant<std::monostate, Null, bool, float, Text, Numbers, Object, Method,
                               Function, Global, Local>;

    // A property: where it stands, or where it is moving.
    struct Track {
        Numbers value;
        struct Move {
            Numbers from, to;
            double start, duration;
            std::optional<Vec4> bezier;  // otherwise linear
        };
        std::optional<Move> move;

        Numbers At(double time) const;
    };
    struct Timer {
        double at;
        Function function;
        bool armed = false, fired = false;
    };

    Value Run(std::size_t pc, std::vector<Value> locals);
    Value Call(const Function& function, std::vector<Value> arguments);
    Value Read(const Value& value, const std::vector<Value>& locals) const;
    Value Get(const Value& object, std::size_t attribute);
    void Set(const Value& object, std::size_t attribute, Numbers value);
    Value Invoke(const Value& object, std::size_t method, const std::vector<Value>& arguments);
    Value Construct(const Value& type, const std::vector<Value>& arguments);
    Track* Find(const Object& object, std::string_view property);
    std::string_view Attribute(std::size_t index) const;
    void FireTimers(double time);

    static float Number(const Value& value);
    static Numbers Vector(const Value& value);
    static bool Truthy(const Value& value);

    Scene scene_;
    Vec2 resolution_;
    std::vector<Value> globals_;
    std::vector<std::array<Track, 6>> actors_;
    std::vector<std::array<Track, 3>> lights_;
    std::array<Track, 3> camera_;
    std::vector<Timer> timers_;
    double now_ = 0.0;
    int steps_left_ = 0;
    int depth_ = 0;
};

}  // namespace raf
