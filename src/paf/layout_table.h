#pragma once

#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <vector>

namespace paf {

// The spacing tables in /dev_flash/vsh/etc. One pair exists per resolution.
// vsh.elf: LoadAll 0xBC0F8, getters 0x33FBB8 (grid) and 0x33FBF4 (factor).
class PAF_API LayoutTable {
public:
    static constexpr std::size_t kGridCount = 0x11FA;
    static constexpr std::size_t kFactorCount = 0x8F;

    static std::expected<LayoutTable, std::string> Load(const std::filesystem::path& grid,
                                                        const std::filesystem::path& factor);

    // The table for the current display mode, which the firmware keeps in
    // globals. Set once at startup, before any view loads; it must outlive them.
    static const LayoutTable& Current();
    static void SetCurrent(const LayoutTable* table);

    // Out-of-range indices return 0, as on the console.
    float Grid(std::size_t index) const { return index < grid_.size() ? grid_[index] : 0.0f; }
    float Factor(std::size_t index) const {
        return index < factor_.size() ? factor_[index] : 0.0f;
    }

    // Sizes in widget styles: an id with a factor in its top half and a grid
    // entry in its bottom half, and a value for the factor. 0x33FC30.
    float Resolve(std::uint32_t id, float value) const {
        return Factor(id >> 16) * value + Grid(id & 0xFFFF);
    }

private:
    std::vector<float> grid_;
    std::vector<float> factor_;
};

}  // namespace paf
