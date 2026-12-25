#include "explore_plugin/category.h"

#include "paf/log.h"

#include <algorithm>
#include <charconv>
#include <limits>
#include <numeric>

namespace explore {
namespace {

constexpr std::string_view kSelect = "sel://localhost/";

// These list stored media, games, chats and downloads. Nothing provides them yet, so
// they are empty, as on a new console. xcb:// also lists friends and messages.
constexpr std::string_view kEmptyProviders[] = {
    "xcb://localhost/", "xil://localhost/", "ese://localhost/",
    "now://localhost/", "chat://localhost/",
};

const std::map<std::string, std::string>* Attributes(const xmbml::View& view,
                                                     std::string_view name) {
    const auto found = view.attributes.find(name);
    return found == view.attributes.end() ? nullptr : &found->second;
}

char Fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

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
        if (!entry.src.empty()) row.attributes["file"] = std::string(url.substr(0, hash));
        if (!entry.src.empty()) row.attributes["src"] = entry.src;
    }
    return rows;
}

Row FriendRow(const np::Person& person, const Console& console) {
    const auto unread = std::ranges::count_if(console.messages, [&](const np::Message& message) {
        return !message.sent && !message.read && message.person == person.id;
    });
    return {.type = "x-xcb/person",
            .attributes = {{"id", person.id},
                           {"name", person.name},
                           {"avatar", person.avatar},
                           {"presence", std::to_string(static_cast<int>(person.presence))},
                           {"in_game", person.in_game ? "1" : ""},
                           {"detail", person.detail},
                           {"comment", person.comment},
                           {"plus", person.plus ? "1" : ""},
                           {"last_seen", std::to_string(person.last_seen.count())},
                           {"unread", std::to_string(unread)}}};
}

// The friends a query asks for, by name. Only the order that is chosen has any.
std::vector<Row> Friends(std::string_view query, const Console& console) {
    constexpr std::string_view kStatus = "Person:Common.stat.status ";
    const auto status = query.find(kStatus);
    const bool named = query.contains("friend_named");
    if (status == query.npos || named != console.friends_by_name) return {};
    const std::string_view wanted = query.substr(status + kStatus.size());
    const int low = wanted.front() - '0';
    const int high = named && wanted.size() > 2 ? wanted[2] - '0' : low;
    std::vector<np::Person> found;
    for (const np::Person& person : console.friends) {
        const int presence = static_cast<int>(person.presence);
        if (presence >= low && presence <= high) found.push_back(person);
    }
    std::ranges::stable_sort(found, [](const np::Person& a, const np::Person& b) {
        return std::ranges::lexicographical_compare(a.name, b.name, {}, Fold, Fold);
    });
    // The offline ones by when they were last there (sort=-timeLastUsed).
    if (query.contains("sort=-Person:Common.stat.timeLastUsed")) {
        std::ranges::stable_sort(found, {}, [](const np::Person& person) {
            const auto ago = person.last_seen.count();
            return ago < 0 ? std::numeric_limits<decltype(person.last_seen.count())>::max() : ago;
        });
    }
    std::vector<Row> rows;
    for (const np::Person& person : found) rows.push_back(FriendRow(person, console));
    return rows;
}

template <typename Wanted>
std::vector<Row> Messages(const Console& console, Wanted wanted) {
    std::vector<Row> rows;
    for (const np::Message& message : console.messages) {
        if (!wanted(message)) continue;
        const auto other = std::ranges::find(console.friends, message.person, &np::Person::id);
        rows.push_back({.type = "x-xcb/message",
                        .attributes = {{"id", message.id},
                                       {"person", message.person},
                                       {"name", other == console.friends.end() ? "" : other->name},
                                       {"subject", message.subject},
                                       {"body", message.body},
                                       {"time", std::to_string(message.time)},
                                       {"sent", message.sent ? "1" : ""},
                                       {"read", message.read ? "1" : ""}}});
    }
    return rows;
}

// The rows of a query. `file` is where it stands.
std::vector<Row> Query(const std::string& file, const std::string& src, const LoadFile& load,
                       const Console& console) {
    if (src.starts_with('#')) return ReadRows(file + src, load);
    if (src.starts_with(kSelect)) {
        const auto target = Select(src, console);
        return target ? ReadRows(*target, load) : std::vector<Row>();
    }
    if (src.starts_with("xcb://localhost/query?") && src.contains("friend_")) {
        return Friends(src, console);
    }
    if (src == "user://localhost/create") return {{.type = "x-user/user", .attributes = {}}};
    if (src == "user://localhost/users") {
        std::vector<Row> rows;
        for (const Person& person : console.people) {
            Row& row = rows.emplace_back("x-user/user");
            row.attributes = {
                {"id", person.id}, {"name", person.name}, {"avatar", person.avatar}};
            if (person.logged_in) row.attributes["logged_in"] = "1";
        }
        return rows;
    }
    if (std::ranges::none_of(kEmptyProviders, [&](std::string_view provider) {
            return src.starts_with(provider);
        })) {
        paf::Log("explore_plugin: nothing provides {}", src);
    }
    return {};
}

// What the rows for signing in look like depends on it. 0x186A98.
void SetSignIn(Row& row, const Console& console) {
    if (row.type != "x-xmb/xmlnpsignup" || row.attribute("info") != "regcam_reg") return;
    row.attributes["account"] = console.signed_in     ? "signed_in"
                                : console.signing_in  ? "signing_in"
                                : console.has_account ? "yes"
                                                      : "";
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
        segment.rows = Query(std::string(name), entry.src, load, console);
        for (Row& row : segment.rows) SetSignIn(row, console);
    }
    return segments;
}

bool IsFolder(const Row& row) {
    // Lists that nothing provides stay closed, unless they say what they lack.
    return row.type == "x-xcb/person" || row.type == "x-xmb/xmlmessagelist" ||
           (row.type == "x-xmb/folder-pixmap" &&
            (row.attribute("child") == "segment" || !row.attribute("str_noitem").empty()));
}

std::vector<Segment> ReadFolder(const Row& row, const LoadFile& load, const Console& console) {
    if (row.type == "x-xcb/person") {
        // xcb://localhost/query?sort=-Message:Common.timeCreated&cond=Ae+Message:Message.other
        const std::string id(row.attribute("id"));
        return {{.key = "messages", .rows = Messages(console, [&](const np::Message& message) {
                     return message.person == id;
                 })}};
    }
    if (row.type == "x-xmb/xmlmessagelist") {
        const bool sent = row.attribute("info") == "send";
        return {{.key = "messages", .rows = Messages(console, [&](const np::Message& message) {
                     return message.sent == sent;
                 })}};
    }
    const std::string file(row.attribute("file")), src(row.attribute("src"));
    if (row.attribute("child") == "segment") return ReadCategory(file + src, load, console);
    return {{.key = "rows", .rows = Query(file, src, load, console)}};
}

std::string Identity(const Row& row) {
    for (const char* const name : {"id", "info", "title_rsc", "content_type"}) {
        if (const auto value = row.attribute(name); !value.empty()) {
            return row.type + ' ' + std::string(value);
        }
    }
    return row.type;
}

std::vector<std::size_t> LoadOrder(const std::vector<Segment>& segments) {
    std::vector<std::size_t> order(segments.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, {}, [&](std::size_t i) { return segments[i].priority; });
    return order;
}

}  // namespace explore
