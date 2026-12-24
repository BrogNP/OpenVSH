#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <type_traits>
#include <vector>

namespace gfx {

enum class TextureId : std::uint32_t {};
enum class PipelineId : std::uint32_t {};

inline constexpr std::size_t kMaxTextures = 4;
inline constexpr std::size_t kMaxConstants = 256;

// The picture being built. It can be sampled by draws to other targets.
inline constexpr TextureId kScreen{0};
// A 1x1 transparent texture, for slots a shader does not use.
inline constexpr TextureId kNoTexture{1};

// Triangle strips, by default one of four vertices. Shaders see `constants` as
// the uniform block at binding 0, the textures at bindings 1 to 4 and `data` as
// the storage buffer at binding 5.
struct Draw {
    PipelineId pipeline{};
    std::array<TextureId, kMaxTextures> textures{kNoTexture, kNoTexture, kNoTexture, kNoTexture};
    std::array<std::byte, kMaxConstants> constants{};
    std::span<const std::byte> data;  // must stay valid until the frame is drawn
    std::uint32_t vertices = 4;
    std::uint32_t instances = 1;
    TextureId target = kScreen;  // kScreen or one from Renderer::CreateTarget
    bool clear = false;          // sets the target to transparent black first

    template <typename T>
    void SetConstants(const T& value) {
        static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= kMaxConstants);
        std::memcpy(constants.data(), &value, sizeof(T));
    }
};

// Drawn in order, later entries on top.
using DrawList = std::vector<Draw>;

}  // namespace gfx
