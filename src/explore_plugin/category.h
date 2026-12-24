#pragma once

#include "xmbml/xmbml.h"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace explore {

// What decides which rows appear. These defaults describe a retail console
// that has never been online.
struct Console {
    bool signed_in = false;    // sceLoginServiceGetNpStatus gives 3
    bool has_account = false;  // the user has a PSN account. 0x20A8F0
    bool has_plus = false;     // 0x20A948
    bool remote_play = false;  // 0x1FCFC4
    // Settings 0x7D (/setting/dlna/dlnaFlag) and 0x64
    // (/setting/game/ps2emuSaveUtility), with their defaults.
    bool media_servers = true;
    bool ps2_saves = false;
};

struct Row {
    std::string type;  // such as x-xmb/xmlplaylist
    std::map<std::string, std::string> attributes;

    // Empty when absent.
    std::string_view attribute(const std::string& name) const {
        const auto found = attributes.find(name);
        return found == attributes.end() ? std::string_view() : found->second;
    }
};

// One query of a category's root view, with the rows it gives.
struct Segment {
    std::string key;
    // Lower numbers load first, and the first row to arrive gets the focus.
    int priority = 0;
    std::vector<Row> rows;
};

// Gives a file of /dev_flash/vsh/resource/explore/xmb, or null.
using LoadFile = std::function<const xmbml::Document*(std::string_view name)>;

// What a sel:// query stands for: "file.xml#view", or nothing. 0x1D4588.
std::optional<std::string> Select(std::string_view url, const Console& console);

// The segments of a category, in display order. `url` is "file.xml#view".
std::vector<Segment> ReadCategory(std::string_view url, const LoadFile& load,
                                  const Console& console);

// Indices into `segments` in the order they load. 0x484E4.
std::vector<std::size_t> LoadOrder(const std::vector<Segment>& segments);

}  // namespace explore
