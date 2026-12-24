#include "raf/player.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <stdexcept>
#include <utility>

namespace raf {
namespace {

// Limits against a script that never ends. The boot logo is far below them.
constexpr int kMaxSteps = 1 << 20;
constexpr int kMaxDepth = 32;
constexpr std::size_t kMaxTimers = 64;
constexpr std::size_t kMaxStack = 1024;
constexpr std::size_t kMaxVector = 16;

constexpr std::array<std::string_view, 6> kActorProperties{"position", "scale",     "rotation",
                                                           "color",    "uv_offset", "uv_scale"};
constexpr std::array<std::string_view, 3> kLightProperties{"position", "color", "attenuation"};
constexpr std::array<std::string_view, 3> kCameraProperties{"position", "direction", "up"};

[[noreturn]] void Fail(std::string_view why) {
    throw std::runtime_error(std::format("script: {}", why));
}

template <typename T>
auto& At(T& list, std::size_t index) {
    if (index >= list.size()) Fail("something is out of range");
    return list[index];
}

template <std::size_t N>
std::vector<float> ToNumbers(const std::array<float, N>& value) {
    return {value.begin(), value.end()};
}

template <std::size_t N>
std::array<float, N> ToArray(const std::vector<float>& value) {
    if (value.size() != N) Fail("a vector has the wrong length");
    std::array<float, N> out;
    std::ranges::copy(value, out.begin());
    return out;
}

// Column vectors, matrices as rows.
using Matrix = std::array<Vec4, 4>;

Vec3 Add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 Subtract(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
float Dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec3 Normalize(const Vec3& a) {
    const float length = std::sqrt(Dot(a, a));
    return length > 0.0f ? Vec3{a[0] / length, a[1] / length, a[2] / length} : a;
}

Matrix Multiply(const Matrix& a, const Matrix& b) {
    Matrix out{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            for (int k = 0; k < 4; ++k) out[i][j] += a[i][k] * b[k][j];
        }
    }
    return out;
}

Vec4 Transform(const Matrix& m, const Vec3& p, float w) {
    Vec4 out;
    for (int i = 0; i < 4; ++i) out[i] = m[i][0] * p[0] + m[i][1] * p[1] + m[i][2] * p[2] + m[i][3] * w;
    return out;
}

Vec3 Xyz(const Vec4& v) { return {v[0], v[1], v[2]}; }

// Only the rotation about x is ever used, so the order of the three is not known.
Matrix ModelMatrix(const Vec3& position, const Vec3& rotation, const Vec3& scale) {
    const float sx = std::sin(rotation[0]), cx = std::cos(rotation[0]);
    const float sy = std::sin(rotation[1]), cy = std::cos(rotation[1]);
    const float sz = std::sin(rotation[2]), cz = std::cos(rotation[2]);
    const Matrix x{{{1, 0, 0, 0}, {0, cx, -sx, 0}, {0, sx, cx, 0}, {0, 0, 0, 1}}};
    const Matrix y{{{cy, 0, sy, 0}, {0, 1, 0, 0}, {-sy, 0, cy, 0}, {0, 0, 0, 1}}};
    const Matrix z{{{cz, -sz, 0, 0}, {sz, cz, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
    const Matrix size{{{scale[0], 0, 0, 0}, {0, scale[1], 0, 0}, {0, 0, scale[2], 0}, {0, 0, 0, 1}}};
    Matrix out = Multiply(Multiply(Multiply(z, y), x), size);
    for (int i = 0; i < 3; ++i) out[i][3] = position[i];
    return out;
}

Matrix ViewMatrix(const Vec3& eye, const Vec3& direction, const Vec3& up) {
    const Vec3 forward = Normalize(Subtract(Add(eye, direction), eye));
    const Vec3 side = Normalize(Cross(forward, up));
    const Vec3 above = Cross(side, forward);
    return {{{side[0], side[1], side[2], -Dot(side, eye)},
             {above[0], above[1], above[2], -Dot(above, eye)},
             {-forward[0], -forward[1], -forward[2], Dot(forward, eye)},
             {0, 0, 0, 1}}};
}

Matrix Perspective(float yfov, float aspect, float znear, float zfar) {
    const float f = 1.0f / std::tan(yfov * 0.5f);
    return {{{f / aspect, 0, 0, 0},
             {0, f, 0, 0},
             {0, 0, (zfar + znear) / (znear - zfar), 2.0f * zfar * znear / (znear - zfar)},
             {0, 0, -1, 0}}};
}

}  // namespace

float Bezier(float t, const Vec4& p) {
    // Solves x(s) = t by Cardano's formula, then takes y(s), in single precision
    // and in the console's order.
    const float ca = p[2] * -3.0f + p[0] * 3.0f + 1.0f;
    const float c = p[0] * 3.0f / ca;
    const float d = -t / ca;
    const float b = (p[0] * -6.0f + p[2] * 3.0f) / ca;
    const float q = (d + 2.0f * (b * b * b) / 27.0f + b * c / -3.0f) * 0.5f;
    const float third = (c + b * b / -3.0f) / 3.0f;
    const float root = std::sqrt(q * q + third * third * third);
    const float s = std::cbrt(root - q) + std::cbrt(-q - root) + b / -3.0f;
    const float ya = p[2] * -3.0f + p[1] * 3.0f + 1.0f;
    const float yb = p[1] * -6.0f + p[2] * 3.0f;
    const float y = p[1] * 3.0f * s + (ya * (s * s * s) + yb * (s * s));
    // The console would show NaN here. No curve in the boot logo gets there.
    return std::isfinite(y) ? y : t;
}

// raf.sprx: 0x13F24.
Player::Numbers Player::Track::At(double time) const {
    if (!move) return value;
    if (time >= move->start + move->duration) return move->to;
    const float t =
        static_cast<float>(std::clamp((time - move->start) / move->duration, 0.0, 1.0));
    const float f = move->bezier ? Bezier(t, *move->bezier) : t;
    Numbers out = move->from;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] += (move->to[i] - out[i]) * f;
    return out;
}

Player::Player(Scene scene, Vec2 resolution) : scene_(std::move(scene)), resolution_(resolution) {
    for (const std::string& name : scene_.script.globals) {
        // raf.sprx registers these at 0x33CFC.
        Value value;
        if (name == "Actor") value = Object{Host::ActorClass};
        if (name == "Camera") value = Object{Host::CameraClass};
        if (name == "Light") value = Object{Host::LightClass};
        if (name == "OneShotTimer") value = Object{Host::TimerClass};
        if (name == "System") value = Object{Host::System};
        if (name == "INTERPOLATION_LINEAR") value = 1.0f;
        if (name == "INTERPOLATION_BEZIER") value = 2.0f;
        globals_.push_back(std::move(value));
    }
    const auto track = [](const auto& value) { return Track{ToNumbers(value), {}}; };
    for (const Actor& a : scene_.actors) {
        actors_.push_back({track(a.position), track(a.scale), track(a.rotation), track(a.color),
                           track(a.uv_offset), track(a.uv_scale)});
    }
    for (const Light& l : scene_.lights) {
        lights_.push_back({track(l.position), track(l.color), track(l.attenuation)});
    }
    const Camera& c = scene_.camera;
    camera_ = {track(c.position), track(c.direction), track(c.up)};
    steps_left_ = kMaxSteps;
    Run(0, {});
}

float Player::Number(const Value& value) {
    if (const float* const number = std::get_if<float>(&value)) return *number;
    if (const bool* const flag = std::get_if<bool>(&value)) return *flag ? 1.0f : 0.0f;
    Fail("a number is missing");
}

Player::Numbers Player::Vector(const Value& value) {
    if (const Numbers* const numbers = std::get_if<Numbers>(&value)) return *numbers;
    return {Number(value)};
}

bool Player::Truthy(const Value& value) {
    if (std::holds_alternative<std::monostate>(value) || std::holds_alternative<Null>(value)) {
        return false;
    }
    if (const bool* const flag = std::get_if<bool>(&value)) return *flag;
    if (const float* const number = std::get_if<float>(&value)) return *number != 0.0f;
    return true;
}

Player::Value Player::Read(const Value& value, const std::vector<Value>& locals) const {
    if (const Global* const global = std::get_if<Global>(&value)) return At(globals_, global->index);
    if (const Local* const local = std::get_if<Local>(&value)) return At(locals, local->index);
    return value;
}

std::string_view Player::Attribute(std::size_t index) const {
    return At(scene_.script.attributes, index);
}

Player::Track* Player::Find(const Object& object, std::string_view property) {
    const auto pick = [&](const auto& names, auto& tracks) -> Track* {
        const auto found = std::ranges::find(names, property);
        return found == names.end() ? nullptr
                                    : &tracks[static_cast<std::size_t>(found - names.begin())];
    };
    switch (object.host) {
        case Host::Actor: return pick(kActorProperties, At(actors_, object.index));
        case Host::Light: return pick(kLightProperties, At(lights_, object.index));
        case Host::Camera: return pick(kCameraProperties, camera_);
        default: return nullptr;
    }
}

Player::Value Player::Get(const Value& value, std::size_t attribute) {
    const std::string_view name = Attribute(attribute);
    const Object* const object = std::get_if<Object>(&value);
    if (!object) Fail(std::format("{} of something without attributes", name));
    if (object->host == Host::System && name == "resolution") return ToNumbers(resolution_);
    if (object->host == Host::System && name == "timer") return Object{Host::Timers};
    if (object->host == Host::Camera && name == "aspect") return resolution_[0] / resolution_[1];
    if (object->host == Host::Camera && name == "yfov") return scene_.camera.yfov;
    const Track* const track = Find(*object, name);
    if (!track) Fail(std::format("unknown attribute {}", name));
    return track->At(now_);
}

void Player::Set(const Value& value, std::size_t attribute, Numbers numbers) {
    const std::string_view name = Attribute(attribute);
    const Object* const object = std::get_if<Object>(&value);
    Track* const track = object ? Find(*object, name) : nullptr;
    if (!track || numbers.size() != track->value.size()) Fail(std::format("cannot set {}", name));
    *track = {std::move(numbers), {}};
}

// setColor and the like: target, duration, curve, the curve's four numbers.
Player::Value Player::Invoke(const Value& value, std::size_t method,
                             const std::vector<Value>& arguments) {
    const std::string_view name = Attribute(method);
    std::string property(name.starts_with("set") ? name.substr(3) : std::string_view{});
    if (!property.empty() && property[0] >= 'A' && property[0] <= 'Z') property[0] += 'a' - 'A';
    const Object* const object = std::get_if<Object>(&value);
    Track* const track = object ? Find(*object, property) : nullptr;
    if (!track || arguments.empty()) Fail(std::format("cannot call {}", name));

    Numbers target = Vector(arguments[0]);
    if (target.size() != track->value.size()) Fail(std::format("{} has a bad target", name));
    const double duration = arguments.size() > 1 ? Number(arguments[1]) : 0.0f;
    std::optional<Vec4> bezier;
    if (arguments.size() > 2) {
        const float curve = Number(arguments[2]);
        if (curve == 2.0f && arguments.size() > 3) {
            bezier = ToArray<4>(Vector(arguments[3]));
        } else if (curve != 1.0f) {
            Fail("unknown interpolation");
        }
    }
    if (duration <= 0.0) {
        *track = {std::move(target), {}};
    } else {
        track->move = Track::Move{track->At(now_), std::move(target), now_, duration, bezier};
    }
    return {};
}

Player::Value Player::Construct(const Value& type, const std::vector<Value>& arguments) {
    const Object* const object = std::get_if<Object>(&type);
    if (!object) Fail("not a class");
    const auto find = [&](const auto& list, Host host) -> Value {
        const Text* const text = arguments.empty() ? nullptr : std::get_if<Text>(&arguments[0]);
        if (!text) Fail("a name is missing");
        const std::string& id = At(scene_.script.text, text->index);
        const auto found = std::ranges::find_if(list, [&](const auto& item) { return item.id == id; });
        if (found == list.end()) Fail(std::format("the scene has no {}", id));
        return Object{host, static_cast<std::size_t>(found - list.begin())};
    };
    switch (object->host) {
        case Host::ActorClass: return find(scene_.actors, Host::Actor);
        case Host::LightClass: return find(scene_.lights, Host::Light);
        case Host::CameraClass: return Object{Host::Camera};
        case Host::TimerClass: {
            const Function* const function =
                arguments.size() > 1 ? std::get_if<Function>(&arguments[1]) : nullptr;
            if (!function || timers_.size() >= kMaxTimers) Fail("a bad timer");
            timers_.push_back({now_ + Number(arguments[0]), *function});
            return Object{Host::Timer, timers_.size() - 1};
        }
        default: Fail("not a class");
    }
}

Player::Value Player::Call(const Function& function, std::vector<Value> arguments) {
    if (depth_ >= kMaxDepth) Fail("calls are nested too deep");
    arguments.resize(std::max(arguments.size(), function.locals));
    ++depth_;
    Value result = Run(function.at, std::move(arguments));
    --depth_;
    return result;
}

// Until the code halts or the function returns. Opcode names are those used for
// VSMX on the PSP.
Player::Value Player::Run(std::size_t pc, std::vector<Value> locals) {
    std::vector<Value> stack;
    const auto pop_raw = [&] {
        if (stack.empty()) Fail("the stack is empty");
        Value value = std::move(stack.back());
        stack.pop_back();
        return value;
    };
    const auto pop = [&] { return Read(pop_raw(), locals); };

    while (true) {
        if (--steps_left_ < 0) Fail("it does not end");
        if (stack.size() > kMaxStack) Fail("the stack is too deep");
        const auto [word, value] = At(scene_.script.code, pc++);
        const std::uint32_t op = word & 0xFF;
        const std::size_t element = word >> 24;
        switch (op) {
            case 0x01: {  // assign
                Value source = pop();
                const Value target = pop_raw();
                if (const Global* const global = std::get_if<Global>(&target)) {
                    At(globals_, global->index) = source;
                } else if (const Local* const local = std::get_if<Local>(&target)) {
                    At(locals, local->index) = source;
                } else {
                    Fail("cannot assign to that");
                }
                stack.push_back(std::move(source));
                break;
            }
            case 0x02: case 0x03: case 0x04: case 0x05: {  // + - * /
                const Value right = pop(), left = pop();
                const auto apply = [op](float x, float y) {
                    return op == 0x02 ? x + y : op == 0x03 ? x - y : op == 0x04 ? x * y : x / y;
                };
                if (std::holds_alternative<float>(left) && std::holds_alternative<float>(right)) {
                    stack.push_back(apply(Number(left), Number(right)));
                    break;
                }
                // A number goes with every element of a vector.
                Numbers a = Vector(left), b = Vector(right);
                if (std::holds_alternative<float>(left)) a.assign(b.size(), a[0]);
                if (std::holds_alternative<float>(right)) b.assign(a.size(), b[0]);
                if (a.size() != b.size()) Fail("vectors of different lengths");
                for (std::size_t i = 0; i < a.size(); ++i) a[i] = apply(a[i], b[i]);
                stack.push_back(std::move(a));
                break;
            }
            case 0x07: stack.push_back(Number(pop())); break;
            case 0x08: {  // negate
                Value operand = pop();
                if (Numbers* const numbers = std::get_if<Numbers>(&operand)) {
                    for (float& n : *numbers) n = -n;
                } else {
                    operand = -Number(operand);
                }
                stack.push_back(std::move(operand));
                break;
            }
            case 0x09: stack.push_back(!Truthy(pop())); break;
            case 0x0E: case 0x0F: case 0x10: case 0x11:
            case 0x12: case 0x13: case 0x14: case 0x15: {  // == != === !== < <= >= >
                const Value right = pop(), left = pop();
                const Object* const a = std::get_if<Object>(&left);
                const Object* const b = std::get_if<Object>(&right);
                bool result = false;
                if (a && b && op <= 0x11) {
                    result = (*a == *b) == (op == 0x0E || op == 0x10);
                } else {
                    const float x = Number(left), y = Number(right);
                    switch (op) {
                        case 0x0E: case 0x10: result = x == y; break;
                        case 0x0F: case 0x11: result = x != y; break;
                        case 0x12: result = x < y; break;
                        case 0x13: result = x <= y; break;
                        case 0x14: result = x >= y; break;
                        default: result = x > y; break;
                    }
                }
                stack.push_back(result);
                break;
            }
            case 0x20: {  // duplicate
                Value top = pop_raw();
                stack.push_back(top);
                stack.push_back(std::move(top));
                break;
            }
            case 0x22: pop_raw(); break;
            case 0x23: stack.emplace_back(); break;
            case 0x24: stack.push_back(Null{}); break;
            case 0x25: stack.push_back(value != 0); break;
            case 0x26: stack.push_back(static_cast<float>(static_cast<std::int32_t>(value))); break;
            case 0x27: stack.push_back(std::bit_cast<float>(value)); break;
            case 0x28: stack.push_back(Text{value}); break;
            case 0x2A: stack.push_back(Function{value, (word >> 8 & 0xFF) + element}); break;
            case 0x2D: stack.push_back(Local{value}); break;
            case 0x2E: stack.push_back(Global{value}); break;
            case 0x2F: stack.push_back(Get(pop(), value)); break;
            case 0x30: stack.push_back(pop()); stack.push_back(Method{value}); break;
            case 0x31: {  // set an attribute
                Value source = pop();
                Set(pop(), value, Vector(source));
                stack.push_back(std::move(source));
                break;
            }
            case 0x34: {  // read an item
                const auto index = static_cast<std::size_t>(std::max(Number(pop()), 0.0f));
                const Numbers items = Vector(pop());
                stack.push_back(At(items, index));
                break;
            }
            case 0x36: {  // set an item, only used to start timers
                const Value item = pop();
                pop();
                const Value list = pop();
                const Object* const timer = std::get_if<Object>(&item);
                const Object* const timers = std::get_if<Object>(&list);
                if (!timer || !timers || timer->host != Host::Timer || timers->host != Host::Timers) {
                    Fail("cannot set an item of that");
                }
                At(timers_, timer->index).armed = true;
                stack.push_back(item);
                break;
            }
            case 0x39: pc = value; break;
            case 0x3A: if (Truthy(pop())) pc = value; break;
            case 0x3B: if (!Truthy(pop())) pc = value; break;
            case 0x3C: case 0x3D: case 0x3E: {  // call a function, method or constructor
                if (value > stack.size()) Fail("the stack is empty");
                std::vector<Value> arguments(value);
                for (std::size_t i = value; i-- > 0;) arguments[i] = pop();
                const Value callee = pop();
                if (op == 0x3E) {
                    stack.push_back(Construct(callee, arguments));
                } else if (const Method* const method = std::get_if<Method>(&callee);
                           method && op == 0x3D) {
                    stack.push_back(Invoke(pop(), method->name, arguments));
                } else if (const Function* const function = std::get_if<Function>(&callee);
                           function && op == 0x3C) {
                    stack.push_back(Call(*function, std::move(arguments)));
                } else {
                    Fail("cannot call that");
                }
                break;
            }
            case 0x3F: return pop();
            case 0x45: return {};
            case 0x46: case 0x47: break;  // debug information
            case 0x49: {  // build a vector
                if (value > kMaxVector) Fail("a vector is too long");
                Numbers numbers(value);
                for (std::size_t i = value; i-- > 0;) numbers[i] = Number(pop());
                stack.push_back(std::move(numbers));
                break;
            }
            case 0x4A: {
                const Numbers numbers = Vector(pop());
                stack.push_back(At(numbers, value));
                break;
            }
            case 0x4D: {  // set one element of an attribute
                const Value source = pop();
                const Value object = pop();
                Numbers numbers = Vector(Get(object, value));
                At(numbers, element) = Number(source);
                Set(object, value, std::move(numbers));
                stack.push_back(source);
                break;
            }
            default: Fail(std::format("unknown opcode {:#x}", op));
        }
    }
}

void Player::FireTimers(double time) {
    while (true) {
        Timer* next = nullptr;
        for (Timer& timer : timers_) {
            if (timer.armed && !timer.fired && timer.at <= time && (!next || timer.at < next->at)) {
                next = &timer;
            }
        }
        if (!next) break;
        next->fired = true;
        now_ = next->at;
        const Function function = next->function;  // the call may add timers
        Call(function, {});
    }
    now_ = std::max(now_, time);
}

bool Player::Playing(double seconds) const {
    const auto moving = [&](const Track& track) {
        return track.move && seconds < track.move->start + track.move->duration;
    };
    return std::ranges::any_of(timers_, [&](const Timer& timer) {
               return timer.armed && !timer.fired && timer.at > seconds;
           }) ||
           std::ranges::any_of(actors_, [&](const auto& t) { return std::ranges::any_of(t, moving); }) ||
           std::ranges::any_of(lights_, [&](const auto& t) { return std::ranges::any_of(t, moving); }) ||
           std::ranges::any_of(camera_, moving);
}

Frame Player::FrameAt(double seconds, std::uint32_t width, std::uint32_t height) {
    steps_left_ = kMaxSteps;
    FireTimers(seconds);
    const float w = static_cast<float>(width), h = static_cast<float>(std::max(height, 1u));

    Frame frame;
    frame.eye = ToArray<3>(camera_[0].At(seconds));
    const Matrix projection =
        Multiply(Perspective(scene_.camera.yfov, w / h, scene_.camera.znear, scene_.camera.zfar),
                 ViewMatrix(frame.eye, ToArray<3>(camera_[1].At(seconds)),
                            ToArray<3>(camera_[2].At(seconds))));

    for (std::size_t i = 0; i < actors_.size(); ++i) {
        const auto& tracks = actors_[i];
        const Vec4 color = ToArray<4>(tracks[3].At(seconds));
        if (color[3] <= 0.0f) continue;
        const Vec2 offset = ToArray<2>(tracks[4].At(seconds));
        const Vec2 scale = ToArray<2>(tracks[5].At(seconds));
        const Matrix model = ModelMatrix(ToArray<3>(tracks[0].At(seconds)),
                                         ToArray<3>(tracks[2].At(seconds)),
                                         ToArray<3>(tracks[1].At(seconds)));
        // The model spans -1 to 1 in x and z and faces +y.
        Plane plane{.actor = i, .texture = scene_.actors[i].texture, .level = 0};
        plane.world = {Xyz(Transform(model, {-1.0f, 0.0f, 1.0f}, 1.0f)),
                       Xyz(Transform(model, {2.0f, 0.0f, 0.0f}, 0.0f)),
                       Xyz(Transform(model, {0.0f, 0.0f, -2.0f}, 0.0f))};
        for (int k = 0; k < 3; ++k) {
            plane.clip[k] = Transform(projection, plane.world[k], k == 0 ? 1.0f : 0.0f);
        }
        plane.uv = {offset, Vec2{scale[0], 0.0f}, Vec2{0.0f, scale[1]}};
        plane.normal = Normalize(Xyz(Transform(model, {0.0f, 1.0f, 0.0f}, 0.0f)));
        plane.alpha = color[3];

        // The console filters within the nearest level. The planes face the
        // camera, so one level serves all of a plane.
        const auto pixel = [&](int edge) {
            Vec4 c = plane.clip[0];
            if (edge) for (int k = 0; k < 4; ++k) c[k] += plane.clip[edge][k];
            return Vec2{(c[0] / c[3] * 0.5f + 0.5f) * w, (c[1] / c[3] * 0.5f + 0.5f) * h};
        };
        const Vec2 corner = pixel(0);
        const auto length = [&](int edge) {
            const Vec2 end = pixel(edge);
            return std::max(std::hypot(end[0] - corner[0], end[1] - corner[1]), 1e-6f);
        };
        const Texture& texture = scene_.textures[plane.texture];
        const float texels_per_pixel =
            std::max(static_cast<float>(texture[0].width) * std::abs(scale[0]) / length(1),
                     static_cast<float>(texture[0].height) * std::abs(scale[1]) / length(2));
        const float lod = std::log2(texels_per_pixel);
        if (lod > 0.5f) {
            plane.level =
                std::min(static_cast<std::size_t>(std::floor(lod + 0.5f)), texture.size() - 1);
        }
        frame.planes.push_back(plane);
    }

    for (std::size_t i = lights_.size(); i-- > 0;) {  // the first of a kind wins
        const Vec3 color = ToArray<3>(lights_[i][1].At(seconds));
        if (scene_.lights[i].kind == Light::Ambient) frame.ambient = color;
        if (scene_.lights[i].kind != Light::Point) continue;
        frame.light = ToArray<3>(lights_[i][0].At(seconds));
        frame.color = color;
        frame.attenuation = ToArray<3>(lights_[i][2].At(seconds));
    }
    return frame;
}

}  // namespace raf
