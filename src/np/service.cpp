#include "np/service.h"

#include "xuser/users.h"

#include <algorithm>
#include <utility>

namespace np {
namespace {

Service* g_current = nullptr;

constexpr float kSignInMs = 2500.0f;  // of the sample

// 0x80130182, by the table of msgdialog_plugin (0xC738 of basic_plugins).
constexpr const char* kNoNetwork = "msg_error_connect_net_prompt";

std::int64_t Now() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string Avatar(int number) {
    std::string digits = std::to_string(number);
    digits.insert(0, 3 - digits.size(), '0');
    return "/dev_flash/vsh/resource/explore/user/" + digits + ".png";
}

}  // namespace

Service::~Service() {
    if (g_current == this) g_current = nullptr;
}

Service* Service::Current() { return g_current; }
void Service::SetCurrent(Service* service) { g_current = service; }

const Person* Service::Find(std::string_view id) const {
    const auto found = std::ranges::find(friends(), id, &Person::id);
    return found == friends().end() ? nullptr : &*found;
}

int Service::Unread(std::string_view person) const {
    return static_cast<int>(std::ranges::count_if(messages(), [&](const Message& message) {
        return !message.sent && !message.read && message.person == person;
    }));
}

int Service::Watch(std::function<void()> changed) {
    watchers_[++last_watcher_] = std::move(changed);
    return last_watcher_;
}

void Service::Changed() {
    // One of them may add or remove others.
    const auto watchers = watchers_;
    for (const auto& [id, call] : watchers) {
        if (watchers_.contains(id)) call();
    }
}

bool Offline::has_account() const {
    const auto* const users = xuser::Users::Current();
    return users && users->HasAccount();
}

void Offline::Begin(const SignIn&, Done done) { done(kNoNetwork); }
void Offline::Send(Message, Done done) { done(kNoNetwork); }
void Offline::Accept(std::string_view, Done done) { done(kNoNetwork); }
void Offline::Remove(std::string_view, Done done) { done(kNoNetwork); }
void Offline::Block(std::string_view, Done done) { done(kNoNetwork); }

Sample::Sample() {
    using std::chrono::minutes;
    me_ = {.id = "me",
           .name = "OpenVSH_User",
           .avatar = Avatar(0),
           .presence = Presence::Online,
           .comment = "Testing the new XMB",
           .about = "These friends are made up."};
    friends_ = {
        {.id = "1", .name = "Aqua_Wave", .avatar = Avatar(1), .presence = Presence::Online,
         .in_game = true, .detail = "WipEout HD", .comment = "One more lap", .plus = true},
        {.id = "2", .name = "CrossMedia", .avatar = Avatar(2), .presence = Presence::Online,
         .about = "Here since firmware 1.00."},
        {.id = "3", .name = "DualShocker", .presence = Presence::Away,
         .comment = "Back in ten minutes"},
        {.id = "4", .name = "folding_at_home", .avatar = Avatar(3), .last_seen = minutes(95)},
        {.id = "5", .name = "Nagare", .avatar = Avatar(4), .last_seen = minutes(60 * 24 * 40)},
        {.id = "6", .name = "SixAxis", .presence = Presence::Asked},
        {.id = "7", .name = "YellowLight", .presence = Presence::Asking},
    };
    const std::int64_t now = Now();
    messages_ = {
        {.id = "a", .person = "1", .subject = "Tonight?",
         .body = "Are you up for a few races tonight?", .time = now - 600, .read = false},
        {.id = "b", .person = "1", .subject = "Zone record",
         .body = "Zone 62. Beat that.", .time = now - 7200, .read = false},
        {.id = "c", .person = "2", .subject = "Nice theme",
         .body = "The waves look just like I remember them.", .time = now - 90000},
        {.id = "d", .person = "2", .subject = "Thanks!",
         .body = "They should: they are read from the firmware.", .time = now - 86400,
         .sent = true},
    };
    last_message_ = static_cast<int>(messages_.size());
}

void Sample::Begin(const SignIn&, Done done) {
    status_ = Status::SigningIn;
    wait_ms_ = kSignInMs;
    done_ = std::move(done);
    Changed();
}

void Sample::Update(float ms) {
    if (status_ != Status::SigningIn) return;
    wait_ms_ -= ms;
    if (wait_ms_ > 0.0f) return;
    status_ = Status::SignedIn;
    shown_ = friends_;
    const auto done = std::exchange(done_, nullptr);
    Changed();
    if (done) done("");
}

void Sample::Cancel() {
    if (status_ != Status::SigningIn) return;
    done_ = nullptr;
    status_ = Status::SignedOut;
    Changed();
}

void Sample::SignOut() {
    done_ = nullptr;
    status_ = Status::SignedOut;
    shown_.clear();
    Changed();
}

void Sample::SetPresence(Presence presence) {
    me_.presence = presence;
    Changed();
}

void Sample::SetComment(std::string comment) {
    me_.comment = std::move(comment);
    Changed();
}

void Sample::Send(Message message, Done done) {
    message.id = "sent" + std::to_string(++last_message_);
    message.sent = true;
    message.read = true;
    message.time = Now();
    messages_.insert(messages_.begin(), std::move(message));
    Changed();
    done("");
}

void Sample::MarkRead(std::string_view message) {
    const auto found = std::ranges::find(messages_, message, &Message::id);
    if (found == messages_.end() || found->read) return;
    found->read = true;
    Changed();
}

void Sample::Accept(std::string_view person, Done done) {
    const auto found = std::ranges::find(friends_, person, &Person::id);
    if (found != friends_.end()) found->presence = Presence::Online;
    shown_ = friends_;
    Changed();
    done("");
}

void Sample::Remove(std::string_view person, Done done) {
    // The name may belong to one of these.
    const std::string id(person);
    std::erase_if(friends_, [&](const Person& other) { return other.id == id; });
    shown_ = friends_;
    Changed();
    done("");
}

void Sample::Block(std::string_view person, Done done) { Remove(person, std::move(done)); }

}  // namespace np
