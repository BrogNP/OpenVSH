// The rows for people and messages, in Friends. docs/research/friends.md.
#include "explore_plugin/rows.h"

#include "basic_plugins/interface.h"
#include "np/service.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/timer.h"
#include "paf/unicode.h"
#include "paf/view.h"
#include "vsh/date_time.h"

#include <algorithm>
#include <charconv>
#include <string>
#include <string_view>

namespace explore {
namespace {

using Text = paf::PhXmItem::Text;
using Extra = paf::PhXmItem::Extra;

constexpr float kIconFadeMs = 200.0f;     // 0x2714C4
constexpr float kPresenceDelayMs = 200.0f;  // 0x271D3C
constexpr float kPlusDelayMs = 100.0f;    // 0x271D38
constexpr float kBalloonMs = 250.0f;      // 0x27146C

// Layout ids of the card.
constexpr std::uint32_t kTextX = 0x12F, kMessageTextX = 0x12E;
constexpr std::uint32_t kAvatarWidth = 0x12C, kAvatarHeight = 0x12D, kNoAvatarSize = 0x121;
constexpr float kPlusX = -122.0f, kPlusY = 78.0f, kPlusSize = 58.0f;
constexpr float kUnreadX = -122.0f, kUnreadY = 35.0f, kUnreadNumberY = 10.0f;

int Number(std::string_view text) {
    int value = 0;
    std::from_chars(text.data(), text.data() + text.size(), value);
    return value;
}

np::Presence PresenceOf(const Row& row) {
    return static_cast<np::Presence>(Number(row.attribute("presence")));
}

std::u16string OneLine(std::string_view text) {
    std::u16string line = paf::Utf16(text).value_or(u"");
    std::ranges::replace(line, u'\n', u' ');
    return line;
}

// A picture that belongs to the description, by its layout ids. 0xD8E06B04 with 0x380.
void AddIndicator(paf::PhXmItem& item, const paf::View& view, const char* name,
                  const char* texture, std::array<std::uint32_t, 4> place, bool top) {
    const auto image = MakeTexture(texture, view);
    if (!image) return;
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const float height = table.Grid(place[3]);
    item.SetExtra(name,
                  {.to = Extra::To::Description,
                   .offset = {table.Grid(place[0]), table.Grid(place[1]) - (top ? height / 2 : 0),
                              0.0f},
                   .size = {table.Grid(place[2]), height, 0.0f},
                   .texture = *image},
                  0.0f, kPresenceDelayMs, paf::FrameClock::Current());
}

// Extras are drawn in the order of their names, so the shadows come first.
void AddPresence(paf::PhXmItem& item, const paf::View& view, np::Presence presence) {
    const char* const dot = presence == np::Presence::Online ? "tex_indi_Sign_in"
                            : presence == np::Presence::Away ? "tex_indi_AFK"
                            : presence == np::Presence::Offline ? "tex_indi_Sign_out"
                                                                : "tex_indi_None";
    AddIndicator(item, view, "1_onlinesshadow", "item_tex_Profile_Onlines",
                 {0x145, 0x146, 0x158, 0x159}, false);
    AddIndicator(item, view, "2_presence", dot, {0x143, 0x144, 0x156, 0x157}, false);
}

void AddOnIcon(paf::PhXmItem& item, const paf::View& view, const char* name, const char* texture,
               float x, float y, float width, float height, float delay_ms) {
    const auto image = MakeTexture(texture, view);
    if (!image) return;
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const auto units = [&](float value) { return table.Resolve(0x50000, value); };
    item.SetExtra(name,
                  {.to = Extra::To::Icon,
                   .offset = {units(x), units(y), 0.0f},
                   .size = {units(width), units(height), 0.0f},
                   .texture = *image},
                  0.0f, delay_ms, paf::FrameClock::Current());
}

// 0xFB114 and 0xFB378.
void SetAvatar(paf::PhXmItem& item, const std::string& avatar, bool friend_added,
               const paf::View& view) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    item.SetTextX(table.Grid(kTextX));
    if (!avatar.empty() && MakeTexture(avatar, view)) {
        item.SetIconSize({table.Grid(kAvatarWidth), table.Grid(kAvatarHeight), 0.0f});
        if (const auto shadow = MakeTexture("friend_tex_load_shadow", view)) {
            item.SetShadow(*shadow);
        }
        return SetTexture(item, avatar, view, true);
    }
    if (friend_added) {
        item.SetIconSize({table.Grid(kNoAvatarSize), table.Grid(kNoAvatarSize), 0.0f});
        return SetTexture(item, "tex_Avatar_Default", view, true);
    }
    item.SetIconSize({table.Grid(kAvatarWidth), table.Grid(kAvatarHeight), 0.0f});
    if (const auto shadow = MakeTexture("friend_tex_load_shadow", view)) item.SetShadow(*shadow);
    SetTexture(item, "friend_tex_load", view, false);
}

// 0xF927C and 0x1804B0.
void AddBalloon(paf::PhXmItem& item, const paf::View& view, std::string_view comment) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const paf::FrameClock& clock = paf::FrameClock::Current();
    if (comment.empty()) return;
    const auto image = MakeTexture("item_tex_CardBallon", view);
    if (!image) return;
    const float left = table.Grid(0x14F), top = table.Grid(0x150);
    const float width = table.Grid(0x162), height = table.Grid(0x163);
    const auto* const system = basic_plugins::System();
    const auto colour = system ? system->colour() : basic_plugins::Colour{1, 1, 1, 1};
    item.SetExtra("3_baloon",
                  {.offset = {left + width / 2, top - height / 2, 0.0f},
                   .size = {width, height, 0.0f},
                   .texture = *image,
                   .parts = paf::Vec3{120.0f, 66.0f, 0.0f},
                   .colour = colour},
                  kBalloonMs, 0.0f, clock);
    // The box holds one line, in the middle of its height.
    const float size = table.Grid(0x153);
    item.SetExtra("4_speech",
                  {.offset = {left + table.Grid(0x154), top + table.Grid(0x155), 0.0f},
                   .text = OneLine(comment),
                   .text_size = size,
                   .wrap_width = table.Grid(0x164),
                   .anchor = paf::anchor::Left | paf::anchor::Middle},
                  kBalloonMs, 0.0f, clock);
    item.FadeExtra("3_baloon", 1.0f, kBalloonMs, clock);
    item.FadeExtra("4_speech", 1.0f, kBalloonMs, clock);
}

// 0xF8498.
std::u16string DescribeFriend(const Row& row, const paf::View& view) {
    const auto string = [&](const char* name) { return view.GetString(name).value_or(u""); };
    switch (PresenceOf(row)) {
        case np::Presence::Asking: return string("msg_asking_to_add");
        case np::Presence::Asked: return string("msg_asked_to_add");
        case np::Presence::Offline: {
            const int minutes = Number(row.attribute("last_seen"));
            if (minutes < 0) return {};
            const LastSeen seen = DescribeLastSeen(minutes);
            std::u16string text = string(seen.text);
            if (const auto place = text.find(u"%1"); place != text.npos) {
                const std::string number = std::to_string(seen.number);
                text.replace(place, 2, std::u16string(number.begin(), number.end()));
            }
            return text;
        }
        default: return OneLine(row.attribute("detail"));
    }
}

}  // namespace

LastSeen DescribeLastSeen(long long minutes) {
    constexpr long long kHour = 60, kDay = 24 * kHour, kMonth = 30 * kDay;
    // The last limit is 0x26F9D14A000 microseconds times 4.
    if (minutes < 2 * kHour) return {"msg_last_signin_minute_ago", minutes};
    if (minutes < 2 * kDay) return {"msg_last_signin_hour_ago", minutes / kHour};
    if (minutes < 62 * kDay) return {"msg_last_signin_day_ago", minutes / kDay};
    if (minutes < 25 * kMonth) return {"msg_last_signin_month_ago", minutes / kMonth};
    return {"msg_last_signin_more_than_2year_ago", 0};
}

// 0xFB700.
void BuildFriend(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    const np::Presence presence = PresenceOf(row);
    item.SetText(Text::Title, paf::Utf16(row.attribute("name")).value_or(u""));
    SetAvatar(item, std::string(row.attribute("avatar")),
              presence != np::Presence::Asking && presence != np::Presence::Asked, view);
    AddPresence(item, view, presence);
    if (!row.attribute("in_game").empty() &&
        (presence == np::Presence::Online || presence == np::Presence::Away)) {
        AddIndicator(item, view, "1_gameshadow", "item_tex_Profile_Game",
                     {0x145, 0x14C, 0x15C, 0x15D}, true);
        AddIndicator(item, view, "2_game", "tex_indi_Game", {0x143, 0x14A, 0x15A, 0x15B}, true);
    }
    if (!row.attribute("plus").empty()) {
        AddOnIcon(item, view, "5_psplus", "tex_psplus_icon", kPlusX, kPlusY, kPlusSize, kPlusSize,
                  kPlusDelayMs);
    }
}

// 0x181320, 0x1838B4 and 0x180EA8.
void BuildMe(paf::PhXmItem& item, const Row&, const paf::View& view) {
    const np::Service* const service = np::Service::Current();
    if (!service) return;
    const np::Person& me = service->me();
    item.SetText(Text::Title, paf::Utf16(me.name).value_or(u""));
    SetAvatar(item, me.avatar, true, view);
    AddPresence(item, view,
                me.presence == np::Presence::Away ? np::Presence::Away : np::Presence::Online);
    if (me.plus) {
        AddOnIcon(item, view, "5_psplus", "tex_psplus_icon", kPlusX, kPlusY, kPlusSize, kPlusSize,
                  kPlusDelayMs);
    }
}

// 0xEA4CC.
void BuildMessage(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const auto units = [&](float value) { return table.Resolve(0x50000, value); };
    const bool sent = !row.attribute("sent").empty();
    item.SetTextX(table.Grid(kMessageTextX));
    item.SetValuePosition(table.Grid(kMessageTextX), table.Grid(0x137));
    std::u16string subject = OneLine(row.attribute("subject"));
    if (subject.empty() && !sent) subject = OneLine(row.attribute("body"));
    if (subject.empty()) subject = view.GetString("msg_info_none").value_or(u"");
    item.SetText(Text::Title, subject);
    long long time = 0;
    const std::string_view digits = row.attribute("time");
    std::from_chars(digits.data(), digits.data() + digits.size(), time);
    item.SetText(Text::Description, vsh::FormatMoment(time));
    item.SetText(Text::Value, paf::Utf16(row.attribute("name")).value_or(u""));
    if (sent) {
        item.SetIconSize({units(126.0f), units(90.0f), 0.0f});
        return SetTexture(item, "tex_Message_Sent", view, true);
    }
    item.SetIconSize({units(124.0f), units(86.0f), 0.0f});
    SetTexture(item, "tex_Message_Read", view, true);
    if (!row.attribute("read").empty()) return;
    if (const auto unread = MakeTexture("tex_Message_Unread", view)) {
        item.SetBadge(*unread, {units(56.0f), units(30.0f), 0.0f});
    }
}

void FocusRow(paf::PhXmItem& item, const Row& row, const paf::View& view) {
    if (row.type == "x-xmb/xmlnpsignup" && row.attribute("info") == "me") {
        const np::Service* const service = np::Service::Current();
        if (service) AddBalloon(item, view, service->me().comment);
        return;
    }
    if (row.type != "x-xcb/person") return;
    // It stays once the row has had the focus.
    item.SetText(Text::Description, DescribeFriend(row, view));
    AddBalloon(item, view, row.attribute("comment"));
    const int unread = Number(row.attribute("unread"));
    if (unread == 0) return;
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const paf::FrameClock& clock = paf::FrameClock::Current();
    AddOnIcon(item, view, "6_message", "tex_indi_Message", kUnreadX, kUnreadY, 42.0f, 30.0f, 0.0f);
    const std::string number = std::to_string(unread);
    item.SetExtra("7_message_num",
                  {.to = Extra::To::Icon,
                   .offset = {table.Resolve(0x50000, kUnreadX),
                              table.Resolve(0x50000, kUnreadNumberY), 0.0f},
                   .text = std::u16string(number.begin(), number.end()),
                   .text_size = table.Grid(0x16)},
                  0.0f, 0.0f, clock);
}

void UnfocusRow(paf::PhXmItem& item, const Row&) {
    const paf::FrameClock& clock = paf::FrameClock::Current();
    item.FadeExtra("3_baloon", 0.0f, kBalloonMs, clock);
    item.FadeExtra("4_speech", 0.0f, kBalloonMs, clock);
    item.RemoveExtra("6_message");
    item.RemoveExtra("7_message_num");
}

}  // namespace explore
