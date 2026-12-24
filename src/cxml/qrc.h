#pragma once

#include "paf/export.h"

#include <cstdint>
#include <expected>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace cxml {

// Reader for QRC archives: named files, each optionally zlib-compressed, listed
// in a compiled XML tree. The archive itself may also be compressed ("QRCC").
class PAF_API Qrc {
public:
    static std::expected<Qrc, std::string> Parse(std::span<const std::uint8_t> file);

    // The unpacked file, or null.
    const std::vector<std::uint8_t>* Find(std::string_view name) const;
    std::size_t size() const { return files_.size(); }

private:
    std::map<std::string, std::vector<std::uint8_t>, std::less<>> files_;
};

}  // namespace cxml
