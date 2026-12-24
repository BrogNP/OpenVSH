#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

// RAF, the console's scene format. Ported from Nagare's raf.rs, which was
// checked against captures of firmware 4.93: see NAGARE-LICENSE.txt.
namespace raf {

using Vec2 = std::array<float, 2>;
using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;

// A flat square, placed, under one of the textures.
struct Actor {
    std::string id;
    Vec3 position{}, scale{1.0f, 1.0f, 1.0f}, rotation{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    Vec2 uv_scale{1.0f, 1.0f}, uv_offset{};
    std::size_t texture = 0;
};

struct Camera {
    Vec3 position{0.0f, 0.0f, 4.0f}, direction{0.0f, 0.0f, -1.0f}, up{0.0f, 1.0f, 0.0f};
    float yfov = 0.92729f, znear = 0.01f, zfar = 1000.0f;
};

struct Light {
    enum Kind { Point = 0, Ambient = 2 };
    std::string id;
    int kind = Point;
    Vec3 color{1.0f, 1.0f, 1.0f}, position{}, attenuation{1.0f, 0.0f, 0.0f};
};

// One channel, first row first.
struct Level {
    std::uint32_t width, height;
    std::vector<std::uint8_t> texels;
};
using Texture = std::vector<Level>;  // largest first

// VSMX, a compiled script.
struct Script {
    struct Instruction {
        std::uint32_t word, value;
    };
    std::vector<Instruction> code;
    std::vector<std::string> text, attributes, globals;
};

struct Scene {
    std::vector<Actor> actors;
    Camera camera;
    std::vector<Light> lights;
    std::vector<Texture> textures;
    Script script;

    // Throws std::runtime_error, also for a scene that uses anything the boot
    // logo does not.
    static Scene Read(std::span<const std::uint8_t> file);
};

}  // namespace raf
