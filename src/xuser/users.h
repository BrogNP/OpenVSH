#pragma once

#include "paf/export.h"
#include "xsetting/settings.h"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace xuser {

// Settings that each user has, by the numbers in the switch at 0x487C50.
enum class Id : std::uint16_t {
    Wallpaper = 0x5A,
    Font = 0x5B,
    Colour = 0x5F,
};

struct User {
    std::uint32_t id = 0;
    std::string name;    // UTF-8
    std::string avatar;  // a firmware path, or empty
};

// The people who use the console. Their settings are in the registry, below
// /setting/user/00000001, and each has a folder in /dev_hdd0/home. vsh.elf: xUser,
// 0x487318 to 0x48D6C0. docs/research/users.md. They cannot be deleted yet.
class PAF_API Users {
public:
    static constexpr std::size_t kMaxUsers = 16;
    static constexpr std::size_t kMaxName = 64;  // bytes

    // `home` stands for /dev_hdd0/home. Both must outlive this.
    Users(xsetting::Settings& settings, std::filesystem::path home);

    // Set once at startup; it must outlive the plugins.
    static Users* Current();
    static void SetCurrent(Users* users);

    const std::vector<User>& list() const { return users_; }  // by id
    // 0 is the user who is logged in. Null if there is none.
    const User* Find(std::uint32_t id) const;
    std::uint32_t logged_in() const { return logged_in_; }  // 0 if nobody is
    // The one who is logged in without being asked: the only one there is, or the one
    // that was chosen for it. 0 if there is none.
    std::uint32_t LoginAtStart() const;

    // The id of the new user. 0x48B994.
    std::expected<std::uint32_t, std::string> Create(std::string_view name,
                                                     std::string_view avatar);
    // False if there is no such user, or somebody is logged in. 0x489FD8.
    bool Login(std::uint32_t id);

    void Logout() { logged_in_ = 0; }
    // Whether the user who is logged in has signed in before: loginid is not empty.
    bool HasAccount() const;

    // Settings of a user, or of the one who is logged in for 0. 0x489E48.
    std::expected<std::uint32_t, std::string> GetInt(std::uint32_t user, Id id) const;
    bool SetInt(std::uint32_t user, Id id, std::uint32_t value);

private:
    std::string Path(std::uint32_t user, std::string_view key) const;  // 0x487C10
    bool Put(const std::string& path, std::uint32_t value);
    bool Put(const std::string& path, std::string_view value);

    xsetting::Settings& settings_;
    std::filesystem::path home_;
    std::vector<User> users_;
    std::uint32_t logged_in_ = 0;
};

}  // namespace xuser
