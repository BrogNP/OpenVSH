#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <vector>

namespace gfx {

enum class TextureId : std::uint32_t {};
enum class PipelineId : std::uint32_t {};

inline constexpr std::size_t kMaxTextures = 4;
inline constexpr std::size_t kMaxConstants = 256;

// One four-vertex triangle strip. Shaders see `constants` as the uniform block
// at binding 0 and the textures at bindings 1 to 4.
struct Draw {
    PipelineId pipeline;
    std::array<TextureId, kMaxTextures> textures;
    std::array<std::byte, kMaxConstants> constants{};

    template <typename T>
    void SetConstants(const T& value) {
        static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= kMaxConstants);
        std::memcpy(constants.data(), &value, sizeof(T));
    }
};

// Drawn in order, later entries on top.
using DrawList = std::vector<Draw>;

}  // namespace gfx
