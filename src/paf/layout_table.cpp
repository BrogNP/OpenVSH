#include "paf/layout_table.h"

#include "paf/log.h"

#include <cstdlib>
#include <format>
#include <fstream>

namespace paf {
namespace {

std::expected<std::vector<float>, std::string> ReadTextTable(const std::filesystem::path& path,
                                                             std::size_t count) {
    std::ifstream file(path);
    if (!file) return std::unexpected(std::format("cannot open {}", path.string()));
    // One number per line, ignoring anything after it. Like 0xBC018, this stops
    // at the first line without a number, and like 0xBC0F8 it carries on with
    // what it has: the 4.93 272-line grid has a blank line at entry 2584. The
    // console leaves the rest uninitialised; here it is zero.
    std::vector<float> values(count);
    std::string line;
    for (std::size_t i = 0; i < count; ++i) {
        char* end = nullptr;
        if (std::getline(file, line)) values[i] = std::strtof(line.c_str(), &end);
        if (!end || end == line.c_str()) {
            Log("{}: stopped at entry {} of {}", path.string(), i, count);
            break;
        }
    }
    return values;
}

}  // namespace

std::expected<LayoutTable, std::string> LayoutTable::Load(const std::filesystem::path& grid,
                                                          const std::filesystem::path& factor) {
    LayoutTable table;
    auto grid_values = ReadTextTable(grid, kGridCount);
    if (!grid_values) return std::unexpected(grid_values.error());
    auto factor_values = ReadTextTable(factor, kFactorCount);
    if (!factor_values) return std::unexpected(factor_values.error());
    table.grid_ = std::move(*grid_values);
    table.factor_ = std::move(*factor_values);
    return table;
}

namespace {
const LayoutTable* g_current = nullptr;
}

const LayoutTable& LayoutTable::Current() {
    static const LayoutTable empty;  // all zeros, like the firmware before loading
    return g_current ? *g_current : empty;
}

void LayoutTable::SetCurrent(const LayoutTable* table) { g_current = table; }

}  // namespace paf
