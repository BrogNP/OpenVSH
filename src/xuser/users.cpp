#include "xuser/users.h"

#include "paf/log.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <fstream>
#include <system_error>

namespace xuser {
namespace {

struct Default {
    const char* key;
    std::uint32_t number;
    const char* text;  // null for a number
};

#include "xuser/default_table.inc"

constexpr std::string_view kRoot = "/setting/user/";
constexpr const char* kDefaultLogin = "/setting/user/defaultLoginUserId";
constexpr const char* kLastLogin = "/setting/user/lastLoginUserId";
constexpr const char* kLastCreated = "/setting/user/lastCreatedUserId";
constexpr std::size_t kIdDigits = 8;

const char* KeyOf(Id id) {
    switch (id) {
        case Id::Wallpaper: return "/theme/wallpaper";
        case Id::Font: return "/theme/font";
        case Id::Colour: return "/theme/color";
    }
    return "";
}

// The user whose folder this key is, or 0.
std::uint32_t IdOfFolder(std::string_view path) {
    if (!path.starts_with(kRoot)) return 0;
    path.remove_prefix(kRoot.size());
    std::uint32_t id = 0;
    const auto [end, error] = std::from_chars(path.data(), path.data() + path.size(), id);
    return path.size() == kIdDigits && error == std::errc{} && end == path.data() + path.size()
               ? id
               : 0;
}

// The console stores names with the zeroes after them.
std::string Text(const xmw::Registry& registry, const std::string& path) {
    std::string text = registry.GetString(path).value_or("");
    if (const auto end = text.find('\0'); end != text.npos) text.resize(end);
    return text;
}

// At most `limit` bytes, without half a letter at the end.
std::string_view Cut(std::string_view text, std::size_t limit) {
    if (text.size() <= limit) return text;
    while (limit > 0 && (static_cast<unsigned char>(text[limit]) & 0xC0) == 0x80) --limit;
    return text.substr(0, limit);
}

Users* g_current = nullptr;

}  // namespace

Users* Users::Current() { return g_current; }
void Users::SetCurrent(Users* users) { g_current = users; }

Users::Users(xsetting::Settings& settings, std::filesystem::path home)
    : settings_(settings), home_(std::move(home)) {
    const xmw::Registry& registry = settings_.registry();
    for (const std::string& path : registry.Paths()) {
        const std::uint32_t id = IdOfFolder(path);
        if (id == 0 || registry.GetInt(path + "/account/enable").value_or(0) != 1) continue;
        users_.push_back({id, Text(registry, path + "/account/utf8name"),
                          Text(registry, path + "/account/avatarurl")});
    }
    std::ranges::sort(users_, {}, &User::id);
}

const User* Users::Find(std::uint32_t id) const {
    if (id == 0) id = logged_in_;
    const auto found = std::ranges::find(users_, id, &User::id);
    return found == users_.end() ? nullptr : &*found;
}

std::uint32_t Users::LoginAtStart() const {
    if (users_.size() == 1) return users_.front().id;
    const auto chosen = settings_.registry().GetInt(kDefaultLogin).value_or(0);
    return chosen != 0 && Find(chosen) ? chosen : 0;
}

std::string Users::Path(std::uint32_t user, std::string_view key) const {
    return std::format("{}{:08}{}", kRoot, user, key);
}

// 0x4896A4 sets a key, and 0x488F98 makes one that is missing.
bool Users::Put(const std::string& path, std::uint32_t value) {
    xmw::Registry& registry = settings_.registry();
    if (registry.Has(path)) return registry.SetInt(path, value);
    registry.AddFolders(path);
    return registry.AddInt(path, value);
}

bool Users::Put(const std::string& path, std::string_view value) {
    xmw::Registry& registry = settings_.registry();
    if (registry.Has(path)) return registry.SetString(path, value);
    registry.AddFolders(path);
    return registry.AddString(path, value);
}

std::expected<std::uint32_t, std::string> Users::Create(std::string_view name,
                                                        std::string_view avatar) {
    if (users_.size() >= kMaxUsers) return std::unexpected("there are 16 users already");
    const auto last = settings_.registry().GetInt(kLastCreated).value_or(0);
    // -1 stands for none.
    const std::uint32_t highest = users_.empty() ? 0 : users_.back().id;
    const std::uint32_t id = std::max(last == 0xFFFFFFFF ? 0 : last, highest) + 1;
    if (id > 99999999) return std::unexpected("there are no more numbers for users");
    name = Cut(name, kMaxName);

    // 0x48A480. All or nothing, as its transactions are.
    const xmw::Registry before = settings_.registry();
    bool made = Put(Path(id, "/account/utf8name"), name) &&
                Put(Path(id, "/account/avatarurl"), avatar) &&
                Put(Path(id, "/npaccount/accountid"), "") &&
                Put(Path(id, "/npaccount/loginid"), "") &&
                Put(Path(id, "/npaccount/password"), "") &&
                Put(Path(id, "/npaccount/autoSignInEnable"), 1);
    for (const Default& value : kDefaults) {
        const std::string path = Path(id, value.key);
        made = made && (value.text ? Put(path, value.text) : Put(path, value.number));
    }
    // 0x488D00.
    const std::filesystem::path folder = home_ / std::format("{:08}", id);
    std::error_code error;
    if (made) std::filesystem::create_directories(folder / "savedata", error);
    made = made && !error && Put(Path(id, "/account/enable"), 1) && Put(kLastCreated, id) &&
           settings_.Save();
    if (!made) {
        settings_.registry() = before;
        return std::unexpected("the settings or the folder of the user cannot be made");
    }
    // 0x488538, which does not mind if this fails either.
    std::ofstream(folder / "localusername", std::ios::binary) << name;
    users_.push_back({id, std::string(name), std::string(avatar)});
    return id;
}

bool Users::Login(std::uint32_t id) {
    if (logged_in_ != 0 || id == 0 || !Find(id)) return false;
    logged_in_ = id;
    if (settings_.registry().GetInt(kLastLogin).value_or(0) != id) {
        if (!Put(kLastLogin, id) || !settings_.Save()) {
            paf::Log("xuser: cannot keep who logged in last");
        }
    }
    return true;
}

bool Users::HasAccount() const {
    return logged_in_ != 0 &&
           !settings_.registry().GetString(Path(logged_in_, "/npaccount/loginid")).value_or("").empty();
}

std::expected<std::uint32_t, std::string> Users::GetInt(std::uint32_t user, Id id) const {
    const User* const found = Find(user);
    if (!found) return std::unexpected("no such user");
    return settings_.registry().GetInt(Path(found->id, KeyOf(id)));
}

bool Users::SetInt(std::uint32_t user, Id id, std::uint32_t value) {
    const User* const found = Find(user);
    return found && settings_.registry().SetInt(Path(found->id, KeyOf(id)), value) &&
           settings_.Save();
}

}  // namespace xuser
