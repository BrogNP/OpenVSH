#include "custom_render_plugin/mnu.h"

#include <algorithm>
#include <charconv>
#include <format>

namespace custom_render {

std::expected<std::vector<MnuValue>, std::string> ParseMnu(std::span<const std::uint8_t> file) {
    std::string_view text(reinterpret_cast<const char*>(file.data()), file.size());
    if (!text.starts_with("#MNU_1.0")) return std::unexpected("not a settings file");
    std::vector<MnuValue> values;
    while (!text.empty()) {
        const std::size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
        if (line.empty() || line.front() == '#') continue;
        const std::size_t type = line.find(':');
        const std::size_t value = type == line.npos ? line.npos : line.find(':', type + 1);
        if (value == line.npos) return std::unexpected(std::format("bad line \"{}\"", line));
        float number = 0.0f;
        const char* const last = line.data() + line.size();
        const auto [stop, error] = std::from_chars(line.data() + value + 1, last, number);
        if (error != std::errc{} || stop != last) {
            return std::unexpected(std::format("bad line \"{}\"", line));
        }
        values.push_back({line.substr(0, type), number});
    }
    return values;
}

}  // namespace custom_render
