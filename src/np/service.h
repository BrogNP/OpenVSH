#pragma once

#include "paf/export.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace np {

// What sceLoginServiceGetNpStatus gives. 1 is also signing in.
enum class Status { SignedOut = 0, SigningIn = 2, SignedIn = 3 };

// Person:Person.stat.presence.
enum class Presence {
    Asking = 2,   // the other has not answered the request yet
    Asked = 3,    // the request is waiting for an answer here
    Offline = 4,
    Away = 5,
    Online = 6,
};

struct Person {
    std::string id;
    std::string name;    // UTF-8, like the texts below
    std::string avatar;  // a firmware path, or empty
    Presence presence = Presence::Offline;
    bool in_game = false;
    std::string detail;   // statusDetail: the game, or what it says
    std::string comment;  // userStatus: the balloon
    std::string about;    // for the profile
    bool plus = false;
    // How long ago an offline friend was last there. Negative if it is not known.
    std::chrono::minutes last_seen{-1};
};

struct Message {
    std::string id;
    std::string person;  // who sent it, or who it is for
    std::string subject, body;
    std::int64_t time = 0;  // seconds since 1970
    bool sent = false;      // by the user
    bool read = true;
};

struct SignIn {
    std::string id, password;
    bool save_password = false, automatic = false;
};

// How something ended: an empty name for well, or the name of a string that says what
// went wrong. It is in npsignin_plugin or in msgdialog_plugin.
using Done = std::function<void(const std::string& error)>;

// The account and the friends of the user who is logged in. On the console this is
// sceLoginService, vsh::fim and the xcb database, with a server behind them. The
// shell only ever asks this class. Main thread only.
class PAF_API Service {
public:
    Service() = default;
    virtual ~Service();
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    // Set once at startup; it must outlive the plugins. Null in the tests.
    static Service* Current();
    static void SetCurrent(Service* service);

    virtual Status status() const = 0;
    virtual bool has_account() const = 0;  // 0x20A8F0 of explore_plugin
    virtual bool connected() const = 0;    // to a network
    virtual const Person& me() const = 0;
    virtual const std::vector<Person>& friends() const = 0;
    virtual const std::vector<Message>& messages() const = 0;  // newest first

    virtual void Begin(const SignIn& with, Done done) = 0;
    virtual void Cancel() = 0;  // what Begin started
    virtual void SignOut() = 0;
    virtual void SetPresence(Presence presence) = 0;  // Online or Away
    virtual void SetComment(std::string comment) = 0;
    virtual void Send(Message message, Done done) = 0;
    virtual void MarkRead(std::string_view message) = 0;
    virtual void Accept(std::string_view person, Done done) = 0;
    virtual void Remove(std::string_view person, Done done) = 0;
    virtual void Block(std::string_view person, Done done) = 0;

    // Once a frame.
    virtual void Update(float /*ms*/) {}

    const Person* Find(std::string_view id) const;
    int Unread(std::string_view person) const;

    // Calls this whenever anything above has changed, until it is removed.
    int Watch(std::function<void()> changed);
    void Unwatch(int id) { watchers_.erase(id); }

protected:
    void Changed();

private:
    std::map<int, std::function<void()>> watchers_;
    int last_watcher_ = 0;
};

// The one of an ordinary console today: there is no server to sign in to.
class PAF_API Offline : public Service {
public:
    Status status() const override { return Status::SignedOut; }
    bool has_account() const override;
    bool connected() const override { return false; }
    const Person& me() const override { return me_; }
    const std::vector<Person>& friends() const override { return friends_; }
    const std::vector<Message>& messages() const override { return messages_; }
    void Begin(const SignIn&, Done done) override;
    void Cancel() override {}
    void SignOut() override {}
    void SetPresence(Presence) override {}
    void SetComment(std::string) override {}
    void Send(Message, Done done) override;
    void MarkRead(std::string_view) override {}
    void Accept(std::string_view, Done done) override;
    void Remove(std::string_view, Done done) override;
    void Block(std::string_view, Done done) override;

private:
    Person me_;
    std::vector<Person> friends_;
    std::vector<Message> messages_;
};

// Made-up friends, to see and test the screens with: vsh --sample-friends. Nothing
// leaves the computer, and any sign-in ID and password will do.
class PAF_API Sample : public Service {
public:
    Sample();
    Status status() const override { return status_; }
    bool has_account() const override { return true; }
    bool connected() const override { return true; }
    const Person& me() const override { return me_; }
    const std::vector<Person>& friends() const override { return shown_; }
    const std::vector<Message>& messages() const override { return messages_; }
    void Begin(const SignIn& with, Done done) override;
    void Cancel() override;
    void SignOut() override;
    void SetPresence(Presence presence) override;
    void SetComment(std::string comment) override;
    void Send(Message message, Done done) override;
    void MarkRead(std::string_view message) override;
    void Accept(std::string_view person, Done done) override;
    void Remove(std::string_view person, Done done) override;
    void Block(std::string_view person, Done done) override;
    void Update(float ms) override;

private:
    Status status_ = Status::SignedOut;
    float wait_ms_ = 0.0f;
    Done done_;
    int last_message_ = 0;
    Person me_;
    std::vector<Person> friends_, shown_;  // none are shown before signing in
    std::vector<Message> messages_;
};

}  // namespace np
