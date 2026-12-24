#include "explore_plugin/category.h"

#include "paf/log.h"

#include <algorithm>
#include <charconv>
#include <numeric>

namespace explore {
namespace {

constexpr std::string_view kSelect = "sel://localhost/";

// These list stored media, games, friends, chats and downloads. Nothing
// provides them yet, so they are empty, as on a new console.
constexpr std::string_view kEmptyProviders[] = {
    "xcb://localhost/", "xil://localhost/", "ese://localhost/",
    "now://localhost/", "chat://localhost/", "user://localhost/users",
};

const std::map<std::string, std::string>* Attributes(const xmbml::View& view,
                                                     std::string_view name) {
    const auto found = view.attributes.find(name);
    return found == view.attributes.end() ? nullptr : &found->second;
}

std::vector<Row> ReadRows(std::string_view url, const LoadFile& load) {
    const auto hash = url.find('#');
    const xmbml::Document* const file = load(url.substr(0, hash));
    const xmbml::View* const view =
        file && hash != url.npos ? file->Find(url.substr(hash + 1)) : nullptr;
    std::vector<Row> rows;
    if (!view) {
        paf::Log("explore_plugin: no view {}", url);
        return rows;
    }
    // Queries are rows here too: they are folders.
    for (const xmbml::Entry& entry : view->entries) {
        Row& row = rows.emplace_back(entry.type);
        const std::string& name = entry.attr.empty() ? entry.key : entry.attr;
        if (const auto* attributes = Attributes(*view, name)) row.attributes = *attributes;
    }
    return rows;
}

}  // namespace

std::optional<std::string> Select(std::string_view url, const Console& console) {
    if (!url.starts_with(kSelect)) return std::nullopt;
    const auto question = url.find('?');
    if (question == url.npos) return std::nullopt;
    const std::string_view name = url.substr(kSelect.size(), question - kSelect.size());
    const std::string_view target = url.substr(question + 1);

    // What's New and the Store. The ones in Video and TV wait for a bit that
    // the network sets (0x1FC5F8).
    if (name == "welcome") {
        if (target == "type=psn") return "category_psn.xml#seg_welcome";
        if (target == "type=game") return "category_game.xml#seg_welcome";
        return std::nullopt;
    }
    if (name == "fnregist") {
        if (console.signed_in && console.remote_play) return std::nullopt;
        return "category_psn.xml#seg_regist";
    }
    // `ex` lists stored content in the chosen order. `ingame` and `screenshot`
    // need a running game, and `avcroom` a chat room.
    for (const std::string_view absent : {"ex", "ingame", "screenshot", "avcroom"}) {
        if (name == absent) return std::nullopt;
    }

    const struct {
        std::string_view name;
        bool shown;
    } conditions[] = {
        {"nplogin", console.signed_in},
        {"npaccount", console.has_account},
        {"newchat", console.signed_in},
        {"nogold", !console.has_plus},
        {"nopremo", !console.remote_play},
        {"isdlna", console.media_servers},
        {"ps2emusave", console.ps2_saves},
        // Three release targets also hide these (0x1D3A90).
        {"hakoniwa", !console.remote_play},
        {"videoedit", !console.remote_play},
    };
    const auto condition = std::ranges::find(conditions, name, [](const auto& c) { return c.name; });
    if (condition == std::end(conditions)) {
        paf::Log("explore_plugin: nothing decides {}", url);
        return std::nullopt;
    }
    return condition->shown ? std::optional<std::string>(target) : std::nullopt;
}

std::vector<Segment> ReadCategory(std::string_view url, const LoadFile& load,
                                  const Console& console) {
    const auto hash = url.find('#');
    const std::string_view name = url.substr(0, hash);
    const xmbml::Document* const file = load(name);
    const xmbml::View* const view =
        file && hash != url.npos ? file->Find(url.substr(hash + 1)) : nullptr;
    std::vector<Segment> segments;
    if (!view) {
        paf::Log("explore_plugin: no view {}", url);
        return segments;
    }
    for (const xmbml::Entry& entry : view->entries) {
        Segment& segment = segments.emplace_back(entry.key);
        const std::string& table = entry.attr.empty() ? entry.key : entry.attr;
        if (const auto* attributes = Attributes(*view, table)) {
            if (const auto found = attributes->find("focus_priority"); found != attributes->end()) {
                const std::string& text = found->second;
                std::from_chars(text.data(), text.data() + text.size(), segment.priority);
            }
        }
        if (entry.src.starts_with('#')) {
            segment.rows = ReadRows(std::string(name) + entry.src, load);
        } else if (entry.src.starts_with(kSelect)) {
            if (const auto target = Select(entry.src, console)) {
                segment.rows = ReadRows(*target, load);
            }
        } else if (entry.src == "user://localhost/create") {
            segment.rows.push_back({.type = "x-user/user", .attributes = {}});
        } else if (std::ranges::none_of(kEmptyProviders, [&](std::string_view provider) {
                       return entry.src.starts_with(provider);
                   })) {
            paf::Log("explore_plugin: nothing provides {}", entry.src);
        }
    }
    return segments;
}

std::vector<std::size_t> LoadOrder(const std::vector<Segment>& segments) {
    std::vector<std::size_t> order(segments.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, {}, [&](std::size_t i) { return segments[i].priority; });
    return order;
}

}  // namespace explore
