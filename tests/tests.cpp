#include "test_plugin.h"

#include "category_setting_plugin/setting_list.h"
#include "custom_render_plugin/icon_settings.h"
#include "custom_render_plugin/mnu.h"
#include "custom_render_plugin/particles.h"
#include "custom_render_plugin/scene.h"
#include "custom_render_plugin/scene_tables.h"
#include "custom_render_plugin/system_colour.h"
#include "custom_render_plugin/wave.h"
#include "cxml/qrc.h"
#include "explore_plugin/category.h"
#include "gfx/renderer.h"
#include "oskfullkeypanel_plugin/key_map.h"
#include "paf/controls.h"
#include "paf/font.h"
#include "paf/gim.h"
#include "paf/job.h"
#include "paf/key_repeat.h"
#include "paf/layout_table.h"
#include "paf/menu_list.h"
#include "paf/module.h"
#include "paf/pad.h"
#include "paf/png.h"
#include "paf/rco.h"
#include "paf/sound.h"
#include "paf/text.h"
#include "paf/timer.h"
#include "paf/unicode.h"
#include "paf/view.h"
#include "paf/xm_bar.h"
#include "paf/xm_list.h"
#include "paf_ext/ac3.h"
#include "platform/crypto.h"
#include "platform/path_resolver.h"
#include "pup/keys.h"
#include "pup/pup.h"
#include "raf/player.h"
#include "sysconf_plugin/setting_page.h"
#include "sysconf_plugin/sound_config.h"
#include "sysconf_plugin/theme_config.h"
#include "vsh/date_time.h"
#include "xmbml/xmbml.h"
#include "xmw/registry.h"
#include "xsetting/settings.h"
#include "xuser/users.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <string_view>
#include <thread>

namespace {

int g_failures = 0;

void Expect(bool ok, const char* what, int line) {
    if (ok) return;
    ++g_failures;
    std::printf("FAILED line %d: %s\n", line, what);
}
#define EXPECT(condition) Expect((condition), #condition, __LINE__)

bool Near(float a, float b, float tolerance = 1e-4f) { return std::abs(a - b) <= tolerance; }

using std::chrono::microseconds;

void TestFrameClock() {
    paf::FrameClock clock;
    for (int i = 0; i < 6; ++i) clock.Update(microseconds(16667));
    EXPECT(clock.elapsed_frames() == 1.0f);
    for (int i = 0; i < 6; ++i) clock.Update(microseconds(33400));
    EXPECT(clock.elapsed_frames() == 2.0f);  // 2.004 snaps down
    for (int i = 0; i < 6; ++i) clock.Update(microseconds(6944));
    EXPECT(Near(clock.elapsed_frames(), 0.41664f));  // 144 Hz stays fractional
    for (int i = 0; i < 6; ++i) clock.Update(std::chrono::seconds(5));
    EXPECT(Near(clock.elapsed_frames(), 6.0f));  // long stalls are capped at 0.1 s
}

void TestNavigationCurve() {
    const paf::FrameClock clock;
    paf::PhTimer timer(clock, 200.0f, 0.0f, paf::Curve::Damp);
    EXPECT(Near(timer.Step(clock), 1.0f / (6.0f * 0.33333299f + 2.2f)));
    float p = timer.progress();
    int frames = 1;
    while (timer.state() != paf::PhTimer::State::Done && frames < 200) {
        const float next = timer.Step(clock);
        EXPECT(next >= p);
        p = next;
        if (++frames == 11) EXPECT(Near(p, 0.9498f, 1e-3f));
    }
    EXPECT(p == 1.0f);
    EXPECT(frames > 40 && frames < 55);
}

void TestTimedCurves() {
    const paf::FrameClock clock;
    paf::PhTimer linear(clock, 500.0f, 0.0f, paf::Curve::Linear);
    for (int i = 0; i < 15; ++i) linear.Step(clock);
    EXPECT(Near(linear.progress(), 0.5f, 0.02f));

    paf::PhTimer delayed(clock, 100.0f, 100.0f, paf::Curve::Sine);
    EXPECT(delayed.Step(clock) == 0.0f);
    EXPECT(delayed.state() == paf::PhTimer::State::Delay);

    paf::PhTimer swing(clock, 100.0f, 0.0f, paf::Curve::Linear, paf::Repeat::PingPong);
    bool peaked = false;
    bool returned = false;
    for (int i = 0; i < 30; ++i) {
        const float p = swing.Step(clock);
        peaked |= p == 1.0f;
        returned |= peaked && p == 0.0f;
    }
    EXPECT(peaked && returned);
}

void TestKeyRepeat() {
    namespace pad = paf::pad;
    using paf::KeyEvent;
    using paf::Keycode;
    using Events = std::vector<KeyEvent>;
    paf::KeyRepeat keys;
    EXPECT((keys.Update(pad::Right, 10.0f) == Events{KeyEvent{Keycode::Right, true, false}}));
    // The delay timer starts at -1, so 296 ms needs 30 frames of 10 ms.
    for (int i = 0; i < 29; ++i) EXPECT(keys.Update(pad::Right, 10.0f).empty());
    EXPECT((keys.Update(pad::Right, 10.0f) == Events{KeyEvent{Keycode::Right, true, true}}));
    for (int i = 0; i < 4; ++i) EXPECT(keys.Update(pad::Right, 10.0f).empty());
    EXPECT((keys.Update(pad::Right, 10.0f) == Events{KeyEvent{Keycode::Right, true, true}}));

    // Presses arrive one per frame; releases arrive together.
    paf::KeyRepeat pair;
    EXPECT(pair.Update(pad::Up | pad::Cross, 10.0f).size() == 1);
    EXPECT(pair.Update(pad::Up | pad::Cross, 10.0f).size() == 1);
    EXPECT(pair.Update(0, 10.0f).size() == 2);

    // Either button can decide.
    paf::KeyRepeat west;
    west.SetKeyAssign(paf::KeyRepeat::KeyAssign::CrossDecides);
    EXPECT((west.Update(pad::Cross, 10.0f) == Events{KeyEvent{Keycode::Decide, true, false}}));
    EXPECT((west.Update(pad::Circle, 10.0f) == Events{KeyEvent{Keycode::Decide, false, false}}));
    EXPECT((west.Update(pad::Circle, 10.0f) == Events{KeyEvent{Keycode::Cancel, true, false}}));

    // Nothing is read while locked, and locks add up.
    paf::KeyRepeat locked;
    locked.Lock();
    locked.Lock();
    locked.Unlock();
    EXPECT(locked.Update(pad::Up, 10.0f).empty());
    locked.Unlock();
    EXPECT(locked.Update(pad::Up, 10.0f).size() == 1);
}

void TestPad() {
    namespace pad = paf::pad;
    using paf::PadState;
    paf::PadReader reader;
    const auto read = [&](PadState first, PadState second = {}) {
        return reader.Update(std::array{first, second});
    };
    EXPECT(read({}) == 0 && reader.active() == -1);

    // The stick: 37 is still nothing, and 70 of what is left makes a direction.
    EXPECT(read({.stick_x = 37}) == 0 && reader.active() == -1);
    EXPECT(read({.stick_x = 86}) == 0 && reader.active() == 0);
    EXPECT(read({.stick_x = 87}) == pad::Right);
    EXPECT(read({.stick_x = 84}) == pad::Right);  // it lets go later
    EXPECT(read({.stick_x = 83}) == 0);
    EXPECT(read({.stick_x = -128}) == pad::Left);
    read({});
    EXPECT(read({.stick_y = 127}) == pad::Down);
    read({});
    EXPECT(read({.stick_y = -128}) == pad::Up);
    read({});

    // Up and down win over left and right on the buttons, but not on the stick.
    EXPECT(read({pad::Up | pad::Right | pad::Cross}) == (pad::Up | pad::Cross));
    read({});
    EXPECT(read({.stick_x = 127, .stick_y = 127}) == (pad::Right | pad::Down));
    read({});
    // The first direction stays while it is held.
    EXPECT(read({pad::Right}) == pad::Right);
    EXPECT(read({pad::Right | pad::Up}) == pad::Right);
    EXPECT(read({pad::Up}) == pad::Up);
    read({});
    read({});

    // A new press takes over from another gamepad.
    EXPECT(read({}, {pad::Circle}) == pad::Circle && reader.active() == 1);
    EXPECT(read({pad::Cross}, {pad::Circle}) == pad::Cross && reader.active() == 0);
    EXPECT(read({pad::Cross}, {pad::Circle}) == pad::Cross);
}

void TestDateTime() {
    std::tm time{};
    time.tm_mon = 11;
    time.tm_mday = 4;
    time.tm_min = 5;
    EXPECT(vsh::FormatDateTime(time, 2, 0) == u"12/4 12:05 AM");
    EXPECT(vsh::FormatDateTime(time, 1, 1) == u"4/12 0:05");
    time.tm_hour = 13;
    EXPECT(vsh::FormatDateTime(time, 0, 0) == u"12/4 1:05 PM");
    EXPECT(vsh::FormatDateTime(time, 0, 1) == u"12/4 13:05");
}

// The rectangles that DrawParts makes: centre and size in pixels, then the region.
void TestParts() {
    gfx::DrawList draws;
    paf::DrawContext context{draws, 1920, 1080, {}, {}, {}};
    const paf::Vec3 image{24.0f, 24.0f, 0.0f};
    const auto rectangle = [&](std::size_t i) {
        std::array<float, 16> values;
        std::memcpy(values.data(), draws[i].constants.data(), sizeof(values));
        return std::array{values[0] * 960.0f, values[1] * 540.0f, values[4] * 960.0f,
                          values[7] * 540.0f, values[12], values[13], values[14], values[15]};
    };
    const auto near = [](const auto& a, const std::array<float, 8>& b) {
        return std::ranges::equal(a, b, [](float x, float y) { return Near(x, y, 0.001f); });
    };
    const std::array white{1.0f, 1.0f, 1.0f, 1.0f};
    constexpr float kThird = 1.0f / 3.0f;
    paf::DrawParts(context, {}, image, {.x = true, .y = true}, {}, {592.0f, 60.0f, 0.0f}, white);
    EXPECT(draws.size() == 9);
    EXPECT(near(rectangle(0), {-292.0f, 26.0f, 8.0f, 8.0f, 0.0f, 0.0f, kThird, kThird}));
    EXPECT(near(rectangle(4), {0.0f, 0.0f, 576.0f, 44.0f, kThird, kThird, kThird, kThird}));
    draws.clear();
    paf::DrawParts(context, {}, image, {.x = true}, {}, {10.0f, 60.0f, 0.0f}, white);
    EXPECT(draws.size() == 2);  // too narrow for a middle
    draws.clear();
    // A quarter turn anticlockwise: what pointed right points up.
    paf::DrawSprite(context, {}, {}, {96.0f, 54.0f, 0.0f}, white, {0.0f, 0.0f, 1.0f, 1.0f},
                    std::numbers::pi_v<float> / 2);
    const auto turned = rectangle(0);
    std::array<float, 16> values;
    std::memcpy(values.data(), draws[0].constants.data(), sizeof(values));
    EXPECT(Near(turned[2], 0.0f, 0.001f) && Near(values[5] * 540.0f, 96.0f, 0.001f));
    EXPECT(Near(values[6] * 960.0f, -54.0f, 0.001f));
}

void TestPlane() {
    const paf::FrameClock clock;
    paf::PhPlane plane("arrow");
    plane.SetSize({30.0f, 30.0f, 0.0f});
    plane.SetAnchor(paf::anchor::Left);
    EXPECT(plane.Centre().x == 15.0f);
    plane.SetAnchor(paf::anchor::Right);
    EXPECT(plane.Centre().x == -15.0f);
    plane.SetAnchor(paf::anchor::Right | paf::anchor::Top);
    EXPECT(plane.Centre().x == -15.0f && plane.Centre().y == -15.0f);
    plane.SetAnchor(paf::anchor::Right);
    plane.offset.MoveTo({-104.8f, 0.0f, 0.0f}, 120.0f, clock);
    plane.alpha.Set(0.0f);
    plane.alpha.MoveTo(1.0f, 100.0f, clock, paf::Curve::Linear);
    plane.StartTextureAnimation(14, 100.0f);
    for (int i = 0; i < 3; ++i) plane.Update(clock);
    EXPECT(plane.alpha.value() > 0.3f && plane.alpha.value() < 0.7f && plane.frame() == 0);
    for (int i = 0; i < 12; ++i) plane.Update(clock);
    EXPECT(plane.alpha.value() == 1.0f && plane.frame() == 2);
    for (int i = 0; i < 72; ++i) plane.Update(clock);
    EXPECT(Near(plane.Centre().x, -119.8f, 0.01f));
    EXPECT(plane.frame() == 0);  // 1450 ms: round again

    int calls = 0;
    plane.SetTimer(1, 40.0f, [&] { ++calls; });
    plane.UpdateTimers(clock);
    EXPECT(calls == 0);
    for (int i = 0; i < 5; ++i) plane.UpdateTimers(clock);
    EXPECT(calls == 1);
    // The timers of a widget below run too.
    auto& child = plane.AddChild(std::make_unique<paf::PhPlane>("child"));
    child.SetTimer(1, 10.0f, [&] { ++calls; });
    child.SetTimer(2, 10.0f, [&] { calls += 100; });
    child.ClearTimer(2);
    plane.UpdateTimers(clock);
    EXPECT(calls == 2);

    EXPECT(paf::DepthScale(0.0f) == 1.0f && Near(paf::DepthScale(-2700.0f), 0.5f));
}

void TestPaths() {
    const platform::PathResolver paths("fw", "bin");
    EXPECT(paths.Resource("/dev_flash/vsh/etc/version.txt") ==
           std::filesystem::path("fw") / "vsh/etc/version.txt");
    EXPECT(!paths.Resource("/dev_flash/../secret"));
    EXPECT(!paths.Resource("/dev_flash//etc"));
    EXPECT(!paths.Resource("/dev_flash/C:/x"));
    EXPECT(!paths.Resource("/dev_hdd0/x"));
    EXPECT(!paths.Resource("/dev_flash2/etc/xRegistry.sys"));
    EXPECT(paths.Writable("/dev_flash2/etc") == std::filesystem::path("bin") / "dev_flash2/etc");
    EXPECT(paths.Writable("/dev_hdd0/home") == std::filesystem::path("bin") / "dev_hdd0/home");
    EXPECT(!paths.Writable("/dev_hdd0/../x"));
    EXPECT(!paths.Writable("/dev_flash/vsh"));
    EXPECT(!paths.Writable("/dev_flash2/../dev_flash/vsh"));
    EXPECT(!paths.Module("/dev_flash/vsh/etc/version.txt"));
}

void TestRegistry() {
    xmw::Registry registry;
    EXPECT(registry.AddFolder("/a"));
    EXPECT(registry.AddInt("/a/n", 0x01020304));
    EXPECT(registry.AddString("/a/s", "hi"));
    EXPECT(!registry.AddInt("/a/n", 5));
    EXPECT(!registry.AddInt("a", 5));
    EXPECT(!registry.SetInt("/a/x", 5));
    auto file = registry.Serialize();
    EXPECT(file.size() == 0x40000);
    // The key "/a", whose checksum was worked out separately.
    const std::vector<std::uint8_t> key = {0x27, 0x79, 0, 2, 3, '/', 'a', 0};
    EXPECT(std::equal(key.begin(), key.end(), file.begin() + 0x10));
    // The number belongs to the key at 8 and ends with a zero.
    const std::vector<std::uint8_t> number = {0, 0, 0, 8, 0x67, 0x82, 0, 4, 1, 1, 2, 3, 4, 0};
    EXPECT(std::equal(number.begin(), number.end(), file.begin() + 0x10000));
    const std::vector<std::uint8_t> end = {0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0, 0};
    EXPECT(std::equal(end.begin(), end.end(), file.begin() + 0x10 + 8 + 10 + 10));
    EXPECT(std::equal(end.begin(), end.end(), file.begin() + 0x10000 + 14 + 12));

    auto read = xmw::Registry::Parse(file);
    EXPECT(read.has_value());
    if (!read) return;
    EXPECT(read->Serialize() == file);
    EXPECT(read->GetInt("/a/n") == 0x01020304u);
    EXPECT(read->GetString("/a/s") == "hi");
    EXPECT(!read->GetInt("/a/s") && !read->GetInt("/a") && !read->GetInt("/b"));
    // A new string moves behind the others; a number stays where it is.
    EXPECT(read->SetString("/a/s", "longer") && read->SetInt("/a/n", 7));
    const auto changed = xmw::Registry::Parse(read->Serialize());
    EXPECT(changed && changed->GetInt("/a/n") == 7u && changed->GetString("/a/s") == "longer");

    for (const std::size_t at : {0x0, 0x15, 0x10009}) {
        auto damaged = file;
        damaged[at] ^= 1;
        EXPECT(!xmw::Registry::Parse(damaged));
    }
    EXPECT(!xmw::Registry::Parse(std::span(file).first(0x20000)));
    // Without its end mark, the list runs into zeros.
    file[0x10 + 28] = 0;
    EXPECT(!xmw::Registry::Parse(file));

    xmw::Registry full;
    const std::string text(0x7FFF, 'x');
    int added = 0;
    while (full.AddString("/" + std::to_string(added), text)) ++added;
    EXPECT(added == 5);  // of 0x30000 bytes
    EXPECT(xmw::Registry::Parse(full.Serialize()).has_value());
}

void TestSettings() {
    using xsetting::Id;
    const auto etc = std::filesystem::temp_directory_path() / "openvsh_tests_etc";
    const auto file = etc / "xRegistry.sys";
    std::filesystem::remove_all(etc);
    {
        xsetting::Settings settings(etc);
        EXPECT(settings.GetInt(Id::Language) == 1u);
        EXPECT(settings.CrossDecides() && settings.SoundEffect());
        EXPECT(settings.GetInt(Id::AudioMultiOutput) == 0u);
        EXPECT(settings.GetInt(Id::CategoryVersion) == 0x45004u);
        const auto name = settings.GetString(Id::Nickname);
        EXPECT(name && name->size() == 7 && name->starts_with("PS3-"));
        EXPECT(!settings.GetInt(static_cast<Id>(0xFFFF)));
        EXPECT(settings.SetSoundEffect(false));
    }
    EXPECT(!xsetting::Settings(etc).SoundEffect());
    // Damage is kept aside, and the backup takes over.
    std::ofstream(file, std::ios::binary) << "nonsense";
    EXPECT(!xsetting::Settings(etc).SoundEffect());
    EXPECT(std::filesystem::file_size(etc / "xRegistry.sys.val") == 8);
    EXPECT(std::filesystem::file_size(file) == 0x40000);
    std::filesystem::remove_all(etc);
}

void TestUtf16() {
    EXPECT(paf::Utf16("User") == u"User");
    EXPECT(paf::Utf16("\xC3\xA9\xE2\x96\xA0\xF0\x9F\x8E\xAE") == u"\u00E9\u25A0\U0001F3AE");
    for (const char* const bad : {"\x80", "\xC3", "\xC0\x80", "\xED\xA0\x80", "\xFF", "\xC3x"}) {
        EXPECT(!paf::Utf16(bad));
    }
}

void TestUsers() {
    using xuser::Id;
    const auto root = std::filesystem::temp_directory_path() / "openvsh_tests_users";
    const auto home = root / "home";
    std::filesystem::remove_all(root);
    {
        xsetting::Settings settings(root / "etc");
        xuser::Users users(settings, home);
        EXPECT(users.list().empty() && users.LoginAtStart() == 0 && !users.Find(0));
        EXPECT(users.Create("User", "/a.png") == 1u);
        EXPECT(users.LoginAtStart() == 1 && !users.GetInt(0, Id::Colour) && !users.Login(2));
        EXPECT(users.Login(1) && !users.Login(1) && users.logged_in() == 1);
        EXPECT(users.GetInt(0, Id::Colour) == 0u && users.SetInt(0, Id::Colour, 5));
        std::ifstream name(home / "00000001/localusername", std::ios::binary);
        EXPECT((std::string{std::istreambuf_iterator<char>(name), {}}) == "User");
        EXPECT(std::filesystem::is_directory(home / "00000001/savedata"));

        const xmw::Registry& registry = settings.registry();
        const std::string user = "/setting/user/00000001";
        EXPECT(registry.Has(user) && registry.Has(user + "/netshare.bX/flickr"));
        EXPECT(registry.GetInt(user + "/keyboard/type") == 0x10u);
        EXPECT(registry.GetInt("/setting/user/lastLoginUserId") == 1u);
        EXPECT(registry.GetInt("/setting/user/lastCreatedUserId") == 1u);
    }
    // They are still there the next time.
    xsetting::Settings settings(root / "etc");
    xuser::Users users(settings, home);
    EXPECT(users.list().size() == 1 && users.list()[0].name == "User");
    EXPECT(users.list()[0].avatar == "/a.png" && users.GetInt(1, Id::Colour) == 5u);
    // A name that is too long loses its last letter whole.
    EXPECT(users.Create(std::string(63, 'a') + "\xC3\xA9", "") == 2u);
    EXPECT(users.Find(2) && users.Find(2)->name == std::string(63, 'a'));
    EXPECT(users.LoginAtStart() == 0);  // two, and none chosen
    while (users.list().size() < xuser::Users::kMaxUsers) {
        if (!users.Create("x", "")) break;
    }
    // The registry has room for 11, and what did not fit leaves nothing behind.
    EXPECT(users.list().size() == 11 && !users.Create("x", ""));
    EXPECT(!settings.registry().Has("/setting/user/00000012"));
    EXPECT(!std::filesystem::exists(home / "00000012"));
    EXPECT(xmw::Registry::Parse(settings.registry().Serialize()).has_value());
    std::filesystem::remove_all(root);
}

void TestDamagedRco() {
    std::vector<std::uint8_t> bytes(0xA4, 0);
    EXPECT(!paf::Rco::Parse(bytes));
    bytes[0] = 'F', bytes[1] = 'R', bytes[2] = 'P', bytes[6] = 1, bytes[7] = 0x30;
    EXPECT(!paf::Rco::Parse(bytes));
    EXPECT(!paf::Rco::Parse({}));
}

void TestDayPhases() {
    using custom_render::PhaseAt;
    const auto is = [](float hour, std::string_view from, std::string_view to, float blend) {
        const auto phase = PhaseAt(hour / 24.0f);
        return phase.from == from && phase.to == to && Near(phase.blend, blend, 1e-3f);
    };
    EXPECT(is(0.0f, "override/night", "override/night", 0.0f));
    EXPECT(is(3.0f, "override/night", "override/yoake", 0.5f));
    EXPECT(is(9.0f, "override/yoake", "override/day", 0.5f));
    EXPECT(is(12.0f, "override/day", "override/day", 0.5f));
    EXPECT(is(21.0f, "override/higure", "override/night", 0.5f));
    EXPECT(PhaseAt(1.0f).to == "override/night");

    // Each month starts on the centre of its own row.
    EXPECT(Near(custom_render::TimeColourAt(0.5f, 1, 1).v * 12.0f - 0.5f, 0.0f));
    EXPECT(Near(custom_render::TimeColourAt(0.5f, 12, 1).v * 12.0f - 0.5f, 11.0f, 1e-3f));
    EXPECT(custom_render::TimeColourAt(0.0f, 2, 29).v == custom_render::TimeColourAt(0.0f, 2, 28).v);
}

void TestIconSettings() {
    using custom_render::Setting;
    const auto apply = [](custom_render::IconSettings& settings, std::string_view text) {
        return settings
            .Apply({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()})
            .has_value();
    };
    custom_render::IconSettings a, b;
    EXPECT(apply(a, "#MNU_1.0\r\nGLASS:float:2\r\nLIT1 ANG X:float:-32.5\r\n\r\n"));
    EXPECT(a[Setting::Glass] == 2.0f && a[Setting::Lit1AngX] == -32.5f);
    EXPECT(apply(b, "#MNU_1.0\nGLASS:float:4"));
    EXPECT(custom_render::IconSettings::Blend(a, b, 0.25f)[Setting::Glass] == 2.5f);
    EXPECT(!apply(a, "GLASS:float:2"));
    EXPECT(!apply(a, "#MNU_1.0\nGLASS"));
    EXPECT(!apply(a, "#MNU_1.0\nGLASS:float:x"));
    EXPECT(!apply(a, "#MNU_1.0\nUNKNOWN:float:1"));
}

std::vector<std::uint8_t> Text(std::string_view text) { return {text.begin(), text.end()}; }

void TestMnu() {
    const auto file = Text("#MNU_1.0\r\nREFR BLUR:float:0.12\r\nCOLOUR SHADER:enum:1\n");
    const auto values = custom_render::ParseMnu(file);
    EXPECT(values && values->size() == 2);
    if (values && values->size() == 2) {
        EXPECT((*values)[0].name == "REFR BLUR" && Near((*values)[0].value, 0.12f));
        EXPECT((*values)[1].name == "COLOUR SHADER" && (*values)[1].value == 1.0f);
    }
    EXPECT(!custom_render::ParseMnu(Text("REFR BLUR:float:0.12")));
}

void TestSceneTables() {
    using namespace custom_render;
    // Worked out by hand from the formulas in 0x4BAD0 and 0x4B928.
    const gfx::Image stripes = StripesTexture();
    EXPECT(stripes.pixels.size() == 16 * 4 * 4);
    EXPECT(stripes.pixels[0] == 127);           // no power yet, half as bright
    EXPECT(stripes.pixels[3 * 16 * 4] == 0);    // the sharpest row is dark at the edge
    EXPECT(stripes.pixels[(3 * 16 + 7) * 4] > 250);
    const gfx::Image encode = EncodeTexture();
    // The two parts add up to the light, which saturates at a half.
    for (const int n : {0, 100, 777, 2047}) {
        const float fine = encode.pixels[n * 4 + 2] / 255.0f;
        const float coarse = encode.pixels[n * 4 + 1] / 255.0f;
        EXPECT(Near(fine * 0.03125f + coarse * 0.5f, static_cast<float>(n) / 4095.0f, 0.003f));
    }
    EXPECT(encode.pixels[4095 * 4 + 1] == 255);

    Noise noise{};
    std::uint32_t counter = 0;
    FillNoise(noise, counter, 1.0f / 255.0f);
    EXPECT(counter == noise.size());
    EXPECT(std::ranges::max(noise) == 7 && std::ranges::min(noise) == 0);
}

void TestPlugin(const std::filesystem::path& program_folder) {
    const platform::PathResolver paths("no-firmware", program_folder);
    int stop_calls = 0;
    {
        paf::ModuleTable modules(paths);
        paf::JobQueue jobs;
        paf::ViewTable views(modules, paths, jobs, 1);
        const std::string module = "/dev_flash/vsh/module/test_plugin.sprx";

        int loaded = 0;
        bool finished = false;
        views.Load({.name = "first", .module = module, .resource = {}}, [&](paf::View&) {
            ++loaded;
        });
        views.Load({.name = "second", .module = module, .resource = {}}, [&](paf::View&) {
            ++loaded;
        });
        views.Load({.name = "missing", .module = "/dev_flash/vsh/module/none.sprx", .resource = {}},
                   [&](paf::View&) { ++loaded; });
        jobs.Start({}, [&] { finished = true; });
        for (int i = 0; i < 500 && !finished; ++i) {
            jobs.Dispatch();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        EXPECT(finished);
        EXPECT(loaded == 2);
        EXPECT(paf::View::Find("missing") == nullptr);

        paf::View* const first = paf::View::Find("first");
        EXPECT(first != nullptr);
        if (first) {
            auto* test = static_cast<TestInterface*>(first->GetInterface(kTestInterface));
            EXPECT(test != nullptr);
            EXPECT(first->GetInterface(12345) == nullptr);
            if (test) {
                test->stop_calls = &stop_calls;
                // Both views share one module, so its counters saw both.
                EXPECT(test->init_calls() == 2);
                EXPECT(test->start_calls() == 2);
            }
        }
        views.Unload("first");
        EXPECT(stop_calls == 1);
        EXPECT(paf::View::Find("first") == nullptr);
        EXPECT(paf::View::Find("second") != nullptr);
    }
    EXPECT(stop_calls == 2);
}

std::vector<std::uint8_t> ReadFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
    return {bytes.begin(), bytes.end()};
}

// Every widget type PafBuildRcoWidget accepts must have the shared attributes.
bool IsWidget(std::uint16_t type) {
    switch (type) {
        case 0x802: case 0x803: case 0x804: case 0x806: case 0x807: case 0x808: case 0x809:
        case 0x80D: case 0x80F: case 0x811: case 0x812: case 0x813: case 0x815: case 0x816:
        case 0x817: case 0x819: case 0x81A: case 0x81C: case 0x81E: case 0x81F: return true;
        default: return false;
    }
}

void TestBar(const paf::Rco& rco, const paf::Rco::Node& node, const paf::LayoutTable& table) {
    paf::PhXmBar bar(rco, node, table);
    EXPECT(bar.count() == static_cast<int>(node.U32(0x58)));
    // xmenu is at (-395, 35). The selected icon sits 225 above it and is larger
    // and more opaque than the others, which sit 215 above it.
    const auto at = [&](int i, float x) {
        const bool selected = i == bar.current();
        const float size = 166.0f * 0.96f * (selected ? 1.0f : 0.7f);
        return Near(bar.IconPosition(i).x, x, 0.01f) &&
               Near(bar.IconPosition(i).y, selected ? 260.0f : 250.0f, 0.01f) &&
               Near(bar.IconSize(i).x, size, 0.01f) && Near(bar.IconSize(i).y, size, 0.01f) &&
               Near(bar.IconAlpha(i), selected ? 1.0f : 0.7f, 0.01f) &&
               Near(bar.LabelPosition(i).x, x, 0.01f) &&
               Near(bar.LabelPosition(i).y, 181.0f, 0.01f) &&
               bar.LabelAlpha(i) == (selected ? 1.0f : 0.0f);
    };
    EXPECT(at(0, -395.0f) && at(1, -185.0f) && at(2, 15.0f));

    paf::FrameClock clock;
    bar.HideFade(0.0f, clock);
    EXPECT(bar.IconAlpha(0) == 0.0f && bar.LabelAlpha(0) == 0.0f && bar.items(0).alpha() == 0.0f);
    // The icons can go long before the bar does.
    bar.ShowFade(0.0f, clock);
    bar.SetTopAlpha(0.0f, 0.5f, 0.0f, clock);
    EXPECT(bar.IconAlpha(0) == 0.0f && bar.LabelAlpha(0) == 0.0f && bar.IconAlpha(1) > 0.0f);
    bar.SetTopAlpha(1.0f, 1.0f, 0.0f, clock);
    bar.HideFade(0.0f, clock);
    bar.ShowFade(240.0f, clock);
    bar.Update(clock);
    bar.Update(clock);
    EXPECT(bar.IconAlpha(0) > 0.0f && bar.IconAlpha(0) < 1.0f);
    for (int i = 0; i < 60; ++i) bar.Update(clock);
    EXPECT(at(0, -395.0f) && at(1, -185.0f) && bar.items(0).alpha() == 1.0f);

    EXPECT(!bar.ScrollLeft(200.0f, clock));
    int moves = 0, sounds = 0;
    bar.on_scroll = [&] { ++sounds; };
    bar.OnKeycode({paf::Keycode::Left, true, false}, clock);
    EXPECT(sounds == 0);  // there is nothing to the left
    bar.on_cursor_move = [&](int now, int before) { moves += now == 1 && before == 0; };
    bar.OnKeycode({paf::Keycode::Right, true, false}, clock);
    bar.OnKeycode({paf::Keycode::Right, false, false}, clock);
    EXPECT(moves == 1 && bar.current() == 1 && sounds == 1);
    // A list hands its sound to the bar.
    bar.items(1).on_scroll();
    EXPECT(sounds == 2);
    float previous = bar.IconPosition(1).x;
    bool steady = true;
    for (int i = 0; i < 60; ++i) {
        bar.Update(clock);
        steady = steady && bar.IconPosition(1).x <= previous + 0.001f;
        previous = bar.IconPosition(1).x;
    }
    EXPECT(steady);
    EXPECT(at(0, -605.0f) && at(1, -395.0f) && at(2, -185.0f));

    // Interrupted moves, then back: everything returns to where it began.
    for (int i = 0; i < 20; ++i) {
        bar.ScrollRight(200.0f, clock);
        bar.Update(clock);
    }
    EXPECT(bar.current() == bar.count() - 1);
    for (int i = 0; i < 20; ++i) {
        bar.ScrollLeft(200.0f, clock);
        bar.Update(clock);
    }
    for (int i = 0; i < 60; ++i) bar.Update(clock);
    EXPECT(bar.current() == 0);
    EXPECT(at(0, -395.0f) && at(1, -185.0f) && at(2, 15.0f) && at(9, 1415.0f));

    // Opening a submenu moves the bar a place to the left and leaves one icon. The
    // others move away and back.
    bar.ScrollRight(0.0f, clock);
    bar.Update(clock);
    const auto settle = [&] {
        for (int i = 0; i < 60; ++i) bar.Update(clock);
    };
    settle();
    bar.SetDepth(1, 200.0f, clock);
    settle();
    EXPECT(Near(bar.IconPosition(1).x, -657.0f, 0.01f) && Near(bar.IconPosition(1).y, 260.0f));
    EXPECT(bar.IconAlpha(1) == 1.0f && bar.LabelAlpha(1) == 0.0f);
    EXPECT(bar.IconAlpha(0) == 0.0f && bar.IconAlpha(2) == 0.0f);
    EXPECT(bar.items(1).LabelAlpha() == 0.0f);
    EXPECT(Near(bar.IconPosition(2).x, -657.0f + 210.0f + 220.0f, 0.01f));
    EXPECT(Near(bar.IconPosition(2).y, 257.0f, 0.01f));
    EXPECT(Near(bar.IconPosition(2).z, -157.2f, 0.01f) && bar.IconPosition(1).z == 0.0f);
    bar.SetDepth(0, 200.0f, clock);
    settle();
    EXPECT(at(0, -605.0f) && at(1, -395.0f) && at(2, -185.0f) && bar.IconPosition(2).z == 0.0f);
    EXPECT(bar.items(1).LabelAlpha() == 1.0f);
    bar.ScrollLeft(200.0f, clock);
    settle();

    // Removing a category closes the gap and keeps the selection.
    const std::string after = bar.list_name(6);
    bar.DeleteList(5);
    EXPECT(bar.count() == 9 && bar.current() == 0 && bar.list_name(5) == after);
    EXPECT(at(0, -395.0f) && at(5, 615.0f) && at(8, 1215.0f));
    while (bar.count() > 1) bar.DeleteList(0);
    bar.DeleteList(0);
    EXPECT(bar.count() == 1 && at(0, -395.0f));
}

// The rows of a category, with the 1080-line spacing: 80 apart, 305 further up
// before the focused row and 95 further down after it.
void TestList(const paf::LayoutTable& table) {
    const paf::FrameClock clock;
    paf::KeyRepeat keys;
    paf::KeyRepeat::SetCurrent(&keys);
    paf::PhXmList list(table);
    list.SetItemType(1);
    int created = 0;
    list.on_create_item = [&](paf::PhXmItem& item, int) {
        ++created;
        item.SetIconSize({100.0f, 100.0f, 0.0f});
        item.SetUnfocusedAlpha(paf::PhXmItem::Text::Description, 0.0f);
    };
    const auto settle = [&] {
        for (int i = 0; i < 60; ++i) list.Update(clock);
    };
    const auto resting = [&](int i) {
        const int rows = i - list.current();
        const float y = -80.0f * static_cast<float>(rows) + (rows < 0 ? 305.0f : 0.0f) -
                        (rows > 0 ? 95.0f : 0.0f);
        const bool focused = rows == 0;
        const paf::PhXmItem* const item = list.item(i);
        return item && Near(list.ItemPosition(i).y, y, 0.01f) &&
               Near(item->scale(), focused ? 1.0f : 0.42f) &&
               Near(item->IconSize().x, focused ? 100.0f : 42.0f, 0.01f) &&
               Near(item->TextAlpha(paf::PhXmItem::Text::Title), focused ? 1.0f : 0.45f) &&
               item->TextAlpha(paf::PhXmItem::Text::Description) == (focused ? 1.0f : 0.0f);
    };

    list.SetItemNum(16, 0, clock);
    EXPECT(created == 7 && list.current() == 0);  // the focused row and six below
    EXPECT(resting(0) && resting(1) && resting(6) && !list.item(7));
    EXPECT(!list.ScrollPrevious(200.0f, clock));

    // A press takes 200 ms, and only the two rows involved leave their places.
    int sounds = 0;
    list.on_scroll = [&] { ++sounds; };
    list.OnKeycode({paf::Keycode::Down, true, false}, clock);
    EXPECT(list.current() == 1 && sounds == 1);
    list.Update(clock);
    EXPECT(!resting(1) && Near(list.ItemPosition(2).y - list.ItemPosition(3).y, 80.0f, 0.01f));
    settle();
    EXPECT(resting(0) && resting(1) && resting(2) && resting(7) && created == 8);

    // The focused title glows while the list has the focus: 0.30 to 0.68 and
    // back, 600 ms each way.
    const auto glow = [&](int i) { return list.item(i)->GlowStrength(); };
    EXPECT(glow(1) == 0.0f);
    list.FocusIn(clock);
    for (int i = 0; i < 18; ++i) list.Update(clock);
    EXPECT(Near(glow(1), 0.49f, 0.02f) && glow(0) == 0.0f && glow(2) == 0.0f);
    for (int i = 0; i < 18; ++i) list.Update(clock);
    EXPECT(Near(glow(1), 0.68f, 0.02f));
    for (int i = 0; i < 36; ++i) list.Update(clock);
    EXPECT(Near(glow(1), 0.30f, 0.02f));
    for (int i = 0; i < 36; ++i) list.Update(clock);
    EXPECT(Near(glow(1), 0.68f, 0.03f));
    // Moving takes it away at once and starts it again on the new row.
    list.ScrollNext(200.0f, clock);
    list.Update(clock);
    EXPECT(glow(1) == 0.0f && Near(glow(2), 0.31f, 0.02f));
    list.ScrollPrevious(200.0f, clock);
    list.FocusOut();
    settle();
    EXPECT(glow(1) == 0.0f && glow(2) == 0.0f);

    // Holding the button walks to the end, and only nearby rows have widgets.
    for (int i = 0; i < 30; ++i) {
        list.OnKeycode({paf::Keycode::Down, true, true}, clock);
        list.Update(clock);
    }
    list.OnKeycode({paf::Keycode::Down, false, false}, clock);
    settle();
    EXPECT(list.current() == 15 && sounds == 15);
    EXPECT(resting(15) && resting(14) && resting(11) && !list.item(10));

    // Rows that arrive one by one.
    list.SetItemNum(0, 0, clock);
    list.OnKeycode({paf::Keycode::Down, true, false}, clock);
    EXPECT(list.count() == 0 && list.current() == 0 && !list.item(0));
    list.InsertItem(0, 200.0f, clock);
    list.InsertItem(1, 200.0f, clock);
    EXPECT(list.current() == 0 && Near(list.item(0)->scale(), 0.42f));
    settle();
    EXPECT(resting(0) && resting(1));
    // One above the focus pushes it down without changing what is focused.
    list.InsertItem(0, 200.0f, clock);
    EXPECT(list.count() == 3 && list.current() == 1);
    settle();
    EXPECT(resting(0) && resting(1) && resting(2));

    list.SetShown(false, 200.0f, clock);
    EXPECT(list.alpha() == 1.0f);
    settle();
    EXPECT(list.alpha() == 0.0f);
    list.SetShown(true, 0.0f, clock);
    EXPECT(list.alpha() == 1.0f);
    paf::KeyRepeat::SetCurrent(nullptr);
}

// The rows of a submenu, which have a value, and what an open submenu does to the
// rows of the category behind it.
void TestSubmenuList(const paf::LayoutTable& table) {
    using Text = paf::PhXmItem::Text;
    const paf::FrameClock clock;
    paf::PhXmList list("xlist", table);
    list.SetItemType(2);
    list.SetItemNum(3, 1, clock);
    const auto settle = [&] {
        for (int i = 0; i < 60; ++i) list.Update(clock);
    };
    EXPECT(Near(list.ItemPosition(0).y, 175.0f, 0.01f));
    EXPECT(Near(list.ItemPosition(1).y, 0.0f, 0.01f));
    EXPECT(Near(list.ItemPosition(2).y, -175.0f, 0.01f));
    EXPECT(Near(list.item(0)->TextAlpha(Text::Value), 0.45f));
    EXPECT(list.item(1)->TextAlpha(Text::Value) == 1.0f);
    EXPECT(list.item(0)->TextAlpha(Text::Explanation) == 1.0f);

    int pushes = 0, repeats = 0;
    list.on_push = [&](bool repeat) { ++(repeat ? repeats : pushes); };
    list.OnKeycode({paf::Keycode::Decide, true, false}, clock);
    list.OnKeycode({paf::Keycode::Decide, true, true}, clock);
    list.OnKeycode({paf::Keycode::Decide, false, false}, clock);
    EXPECT(pushes == 1 && repeats == 1);

    list.SetFocusItemAlpha(0.7f, 200.0f, clock);
    list.SetOtherItemAlpha(0.25f, 200.0f, clock);
    list.MoveOtherItems(100.0f, -50.0f, 200.0f, clock);
    list.ShowLabels(false);
    EXPECT(list.LabelAlpha() == 0.0f);
    settle();
    EXPECT(Near(list.ItemAlpha(1), 0.7f) && Near(list.ItemAlpha(0), 0.25f));
    EXPECT((list.ItemPosition(1) == paf::Vec3{list.ItemPosition(1).x, 0.0f, 0.0f}));
    EXPECT(list.ItemPosition(0).x == 100.0f && list.ItemPosition(2).z == -50.0f);
    EXPECT(Near(list.ItemPosition(0).y, 175.0f, 0.01f));
    list.ShowLabels(true);
    list.UpdateForm(200.0f, clock);
    settle();
    EXPECT(list.ItemPosition(0).x == 0.0f && list.ItemPosition(2).z == 0.0f);
    EXPECT(list.LabelAlpha() == 1.0f);

    // Behind the panel with options.
    list.SetValueLabelAlpha(0.0f, 200.0f, clock);
    list.SetOtherLabelAlpha(0.0f, 200.0f, clock);
    list.item(1)->SetFocusedAlpha(Text::Title, 0.4f);
    settle();
    EXPECT((list.TextAlphas(1) == paf::PhXmItem::TextAlphas{1.0f, 1.0f, 0.0f, 1.0f}));
    EXPECT((list.TextAlphas(0) == paf::PhXmItem::TextAlphas{0.0f, 1.0f, 0.0f, 1.0f}));
    EXPECT(list.item(1)->TextAlpha(Text::Title) == 0.4f);
}

// The options of Key Tone, and moving through a list longer than what is visible.
void TestMenuList(const std::filesystem::path& firmware, const paf::LayoutTable& table) {
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/sysconf_plugin.rco"));
    const auto* const node =
        rco ? rco->Find(paf::Rco::MenuList, "plane_sound_config_operation_sound_LowerMenu")
            : nullptr;
    EXPECT(node != nullptr);
    if (!node) return;
    const paf::FrameClock clock;
    paf::FrameClock::SetCurrent(&clock);
    paf::PhMenuList list(*node, table);
    list.SetPitch(40.0f);
    int pushes = 0, sounds = 0, moves = 0;
    list.on_push = [&](int index) { pushes += index + 1; };
    list.on_push_sound = list.on_scroll_sound = [&] { ++sounds; };
    list.on_cursor_move = [&](int) { ++moves; };
    const auto settle = [&] {
        for (int i = 0; i < 60; ++i) list.Update(clock);
    };
    const auto press = [&](paf::Keycode code, bool repeat = false) {
        list.OnKeycode({code, true, repeat}, clock);
        list.OnKeycode({code, false, false}, clock);
    };
    list.SetSelected(1);
    EXPECT(list.selected() == 0);  // empty
    for (int i = 0; i < 30; ++i) list.AddItem(u"row");

    list.SetSelected(1);
    EXPECT(list.selected() == 1 && list.top() == -8.0f && moves == 1);
    EXPECT(list.glow() == 0.0f && list.scale(1) == 1.0f);
    EXPECT(list.RowY(1) - list.RowY(2) == 40.0f && list.RowY(1) == 40.0f);
    list.SetFocus();
    settle();
    EXPECT(Near(list.scale(1), 1.06f) && list.glow() >= 0.3f && list.glow() <= 0.68f);

    press(paf::Keycode::Up);
    EXPECT(list.selected() == 0 && sounds == 1);
    press(paf::Keycode::Up);
    EXPECT(list.selected() == 0 && sounds == 1);  // it does not wrap
    settle();
    EXPECT(Near(list.scale(1), 1.0f) && Near(list.scale(0), 1.06f) && list.top() == -8.0f);
    press(paf::Keycode::Decide, true);
    EXPECT(pushes == 0);
    press(paf::Keycode::Decide);
    EXPECT(pushes == 1 && sounds == 2);

    // 21 rows are visible, from -8 to 12.
    for (int i = 0; i < 12; ++i) press(paf::Keycode::Down);
    settle();
    EXPECT(list.selected() == 12 && list.top() == -8.0f);
    for (int i = 0; i < 40; ++i) press(paf::Keycode::Down, true);
    settle();
    EXPECT(list.selected() == 29 && list.top() == 9.0f);
    paf::PhPlane other("other");
    other.SetFocus();
    EXPECT(list.glow() == 0.0f);
}

// What the status strip and the clock beside it are made of.
void TestStatusStrip(const std::filesystem::path& firmware, const paf::Rco& xmb,
                     const paf::LayoutTable& table) {
    using paf::Rco;
    const auto* const base = xmb.Find(Rco::Plane, "indi_base");
    const auto* const clock = xmb.Find(Rco::TextBox, "clock");
    EXPECT(base && clock);
    if (!base || !clock) return;
    const auto* const image = xmb.TextureOf(*base, 0x58);
    EXPECT(image && image->name == "tex_indi_bg");
    EXPECT(xmb.TextureOf(*clock, 0x58) == nullptr);
    const paf::PhText text(*clock, table);
    EXPECT(text.size() == 26.0f && text.position().y == -12.0f);

    const auto system = Rco::Parse(ReadFile(firmware / "vsh/resource/system_plugin.rco"));
    const auto* const shadow = system ? system->Find(Rco::Texture, "tex_busy_shadow") : nullptr;
    const auto* const face = system ? system->Find(Rco::Texture, "tex_busy") : nullptr;
    EXPECT(shadow && face);
    if (!shadow || !face) return;
    // Both are DXT5. 46 pixels end inside a block.
    const auto dark = paf::ReadGim(system->TextureData(*shadow).value_or(std::vector<std::uint8_t>{}));
    const auto light = paf::ReadGim(system->TextureData(*face).value_or(std::vector<std::uint8_t>{}));
    EXPECT(dark && dark->width == 46 && dark->pixels.size() == 46 * 46 * 4);
    EXPECT(light && light->width == 36);
    if (!dark || !light) return;
    const auto pixel = [](const gfx::Image& from, std::size_t x, std::size_t y) {
        return &from.pixels[(y * from.width + x) * 4];
    };
    EXPECT(pixel(*dark, 0, 0)[0] == 0 && pixel(*dark, 0, 0)[3] == 255);
    EXPECT(pixel(*dark, 23, 10)[0] > 40);
    EXPECT(pixel(*light, 18, 3)[3] == 255 && pixel(*light, 18, 18)[3] == 255);
    EXPECT(pixel(*light, 18, 10)[3] == 0);
}

void TestSystemColour() {
    const auto at = [](int month, int day, int hour) {
        return custom_render::SystemColourAt(static_cast<float>(hour) / 24.0f, month, day);
    };
    EXPECT(Near(at(12, 1, 12)[0], 0.70f) && Near(at(12, 1, 12)[2], 0.28f));
    EXPECT(Near(at(12, 31, 12)[0], 0.70f - 0.06f * 30.0f / 31.0f));
    EXPECT(Near(at(6, 15, 0)[0], 0.30f) && Near(at(6, 15, 0)[2], 0.32f));
    EXPECT(Near(at(8, 1, 3)[2], (0.77f + 0.32f) / 2) && at(8, 1, 3)[3] == 1.0f);
}

// Every event that Sound Settings names has a handler, and its values come from the
// pages with the options.
void TestSoundConfig(const std::filesystem::path& firmware) {
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/sysconf_plugin.rco"));
    EXPECT(rco.has_value());
    if (!rco) return;
    const auto* const page = rco->Find(paf::Rco::Page, "page_sound_config");
    const auto* const list = rco->Find(paf::Rco::XmList, "xlist_sound_config");
    EXPECT(page && list && page->children.size() == 1);
    if (!page || !list) return;
    const auto handled = [&](const paf::Rco::Node& node, std::size_t offset) {
        const std::string name = rco->EventName(node, offset);
        return std::ranges::any_of(sysconf::SoundConfigEvents(), [&](const auto& event) {
            return name == "native:/" + std::string(event.name);
        });
    };
    for (const std::size_t offset : {0x04, 0x0C, 0x1C}) EXPECT(handled(*page, offset));
    for (const std::size_t offset : {0x38, 0x5C, 0x64, 0x74}) EXPECT(handled(*list, offset));
    for (const char* const options : {"multi_output", "operation_sound"}) {
        const std::string name = std::string("sound_config_") + options;
        const auto* const panel = rco->Find(paf::Rco::Page, "page_" + name);
        const auto* const menu =
            rco->Find(paf::Rco::MenuList, "plane_" + name + "_LowerMenu");
        EXPECT(panel && menu && menu->children.size() == 2);
        if (panel) EXPECT(handled(*panel, 0x0C));
        if (menu) EXPECT(handled(*menu, 0x38) && handled(*menu, 0x80));
    }
    EXPECT(rco->EventName(*page, 0x1000).empty());

    const auto text = [&](const char* item) {
        const auto* const node = [&]() -> const paf::Rco::Node* {
            for (const auto& each : rco->nodes()) {
                if (each.name == item) return &each;
            }
            return nullptr;
        }();
        const auto value = node ? rco->TextOf(1, *node) : std::unexpected(std::string());
        return value ? *value : std::u16string(u"?");
    };
    // Theme Settings, and the panel that its colours are in.
    const auto theme = [&](const paf::Rco::Node* node, std::size_t offset) {
        const std::string name = node ? rco->EventName(*node, offset) : "";
        return std::ranges::any_of(sysconf::ThemeConfigEvents(), [&](const auto& event) {
            return name == "native:/" + std::string(event.name);
        });
    };
    const auto* const theme_page = rco->Find(paf::Rco::Page, "page_theme_config");
    const auto* const theme_list = rco->Find(paf::Rco::XmList, "xlist_theme_config");
    const auto* const colours =
        rco->Find(paf::Rco::MenuList, "plane_menu0_center_LowerMenu");
    for (const std::size_t offset : {0x04, 0x0C, 0x1C}) EXPECT(theme(theme_page, offset));
    for (const std::size_t offset : {0x38, 0x5C, 0x64, 0x74}) EXPECT(theme(theme_list, offset));
    EXPECT(theme(rco->Find(paf::Rco::Page, "page_optionmenu"), 0x0C));
    EXPECT(theme(colours, 0x80) && theme(colours, 0x88));
    EXPECT(text("item_sound_config_operation_sound_off") == u"Off");
    EXPECT(text("item_sound_config_operation_sound_on") == u"On");
}

std::expected<xmbml::Document, std::string> ParseXmbml(std::string_view text) {
    return xmbml::Document::Parse({reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

// A 2 x 5 image whose rows use one filter each.
void TestPng() {
    std::vector<std::uint8_t> file = {
        0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D,
        0x49, 0x48, 0x44, 0x52, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x05,
        0x08, 0x06, 0x00, 0x00, 0x00, 0x6F, 0xB3, 0x3D, 0x9C, 0x00, 0x00, 0x00,
        0x30, 0x49, 0x44, 0x41, 0x54, 0x78, 0xDA, 0x63, 0x60, 0x10, 0x91, 0x3B,
        0xC1, 0x28, 0xA2, 0x78, 0x92, 0x91, 0x4B, 0x54, 0xEE, 0x24, 0x23, 0x03,
        0x33, 0x23, 0x13, 0x17, 0x23, 0x03, 0x23, 0x08, 0x33, 0x8B, 0xF0, 0xF0,
        0xA7, 0xB1, 0x31, 0x32, 0x31, 0xB2, 0x80, 0x78, 0x8C, 0x0C, 0x0C, 0x8C,
        0x00, 0x7B, 0xAC, 0x03, 0xD4, 0x84, 0xD7, 0xBD, 0xA8, 0x00, 0x00, 0x00,
        0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
    const auto image = paf::ReadPng(file);
    EXPECT(image && image->width == 2 && image->height == 5 && image->pixels.size() == 40);
    for (int y = 0; image && y < 5; ++y) {
        for (int x = 0; x < 2; ++x) {
            const std::uint8_t* const p = &image->pixels[(y * 2 + x) * 4];
            EXPECT(p[0] == 30 + 3 * x && p[1] == 20 + y && p[2] == 10 * y + x && p[3] == 200 + y + x);
        }
    }
    for (std::size_t size = 0; size + 12 < file.size(); ++size) {
        EXPECT(!paf::ReadPng(std::span(file).first(size)));
    }
    file[41 + 6] ^= 0xFF;  // inside the packed data
    EXPECT(!paf::ReadPng(file));
}

void TestSelect() {
    using explore::Select;
    const explore::Console offline;
    EXPECT(Select("sel://localhost/isdlna?a.xml#b", offline) == "a.xml#b");
    EXPECT(Select("sel://localhost/welcome?type=psn", offline) == "category_psn.xml#seg_welcome");
    EXPECT(!Select("sel://localhost/welcome?type=video", offline));
    EXPECT(!Select("sel://localhost/ex?root.view_selected.photo", offline));
    EXPECT(!Select("sel://localhost/npaccount?a.xml#b", offline));
    EXPECT(!Select("sel://localhost/ps2emusave?a.xml#b", offline));
    EXPECT(!Select("xcb://localhost/query?a", offline));
    EXPECT(!Select("sel://localhost/", offline));
    const explore::Console away{.signed_in = true, .has_plus = true, .remote_play = true};
    EXPECT(!Select("sel://localhost/fnregist?", away));
    EXPECT(!Select("sel://localhost/hakoniwa?a.xml#b", away));
    EXPECT(!Select("sel://localhost/nogold?a.xml#b", away));
    EXPECT(Select("sel://localhost/nplogin?a.xml#b", away) == "a.xml#b");

    const std::vector<explore::Segment> segments = {
        {"a", 4, {}}, {"b", 0, {}}, {"c", -50, {}}, {"d", 0, {}}};
    EXPECT((explore::LoadOrder(segments) == std::vector<std::size_t>{2, 1, 3, 0}));
}

void TestXmbml() {
    const auto document = ParseXmbml(R"(<?xml version="1.0"?>
        <XMBML version="1.0"><!-- <View id="no"> -->
        <View id="root"><Items><Query class="type:x-xmb/folder-pixmap" key="a" src="#b"/></Items></View>
        <View id="b"><Attributes><Table key="t"><Pair key="k"><String>1 &amp; 2&3</String></Pair>
        </Table></Attributes><Items><Item class='type:x' key="i" attr="t"/> w <Item class="y" key="j"/>
        </Items></View></XMBML>)");
    EXPECT(document.has_value());
    if (!document) return;
    EXPECT(document->views().size() == 2 && !document->Find("no"));
    const xmbml::View* const root = document->Find("root");
    const xmbml::View* const b = document->Find("b");
    EXPECT(root && root->entries.size() == 1 && root->entries[0].src == "#b" &&
           root->entries[0].kind == xmbml::Entry::Kind::Query &&
           root->entries[0].type == "x-xmb/folder-pixmap");
    EXPECT(b && b->entries.size() == 2 && b->entries[0].attr == "t" && b->entries[1].key == "j");
    EXPECT(b && b->attributes.at("t").at("k") == "1 & 2&3");
    for (const char* bad : {"<XMBML>", "<XMBML></View>", "<XMBML a></XMBML>", "<XMBML a=\"", "<", "<a b=c>"}) {
        EXPECT(!ParseXmbml(bad));
    }
}

void TestSettingList() {
    using category_setting::RetailSettings;
    const auto rows = RetailSettings(0x84, false);
    EXPECT(rows.size() == 16);
    EXPECT(rows.front()->id == 0 && rows.front()->icon == 9 && rows.back()->id == 0x0E);
    const auto sound = std::ranges::find(rows, 0x0C, &category_setting::Setting::id);
    EXPECT(sound != rows.end() && (*sound)->plugin == 5 && (*sound)->argument == 9);
    EXPECT(rows.front()->plugin == 7);
    EXPECT(RetailSettings(category_setting::kTargetJapan, false).size() == 17);
    EXPECT(RetailSettings(0x84, true).size() == 9);
}

// Names come from explore_plugin's resource and are drawn with the system font.
// One lit block: the glow is centred on it, symmetric, and fades to nothing.
void TestTextGlow() {
    gfx::Image line{20, 12, 1, std::vector<std::uint8_t>(20 * 12 * 4, 0)};
    for (int y = 4; y < 8; ++y) {
        for (int x = 8; x < 12; ++x) line.pixels[(y * 20 + x) * 4 + 3] = 255;
    }
    const gfx::Image glow = paf::MakeTextGlow(line);
    EXPECT(glow.width == 34 && glow.height == 30 && glow.pixels.size() == 34 * 30 * 4);
    const auto alpha = [&](int x, int y) { return int{glow.pixels[(y * 34 + x) * 4 + 3]}; };
    EXPECT(alpha(16, 14) > 0 && alpha(16, 14) >= alpha(15, 14) && alpha(15, 14) > alpha(12, 14));
    bool symmetric = true;
    for (int y = 0; y < 30; ++y) {
        for (int x = 0; x < 34; ++x) {
            symmetric = symmetric && std::abs(alpha(x, y) - alpha(33 - x, y)) <= 1 &&
                        std::abs(alpha(x, y) - alpha(x, 29 - y)) <= 1;
        }
    }
    EXPECT(symmetric && alpha(0, 0) == 0 && alpha(33, 29) == 0);
    const gfx::Image shadow = paf::MakeTextShadow(line);
    EXPECT(shadow.width == 20 && shadow.height == 16);
    EXPECT(shadow.pixels[(7 * 20 + 9) * 4] > 0 && shadow.pixels[(7 * 20 + 9) * 4] < 255);
    EXPECT(shadow.pixels[(7 * 20 + 9) * 4] == shadow.pixels[(7 * 20 + 9) * 4 + 3]);
    // Solid coverage saturates: the blur keeps its level and the gain is 4.
    gfx::Image solid{80, 80, 1, std::vector<std::uint8_t>(80 * 80 * 4, 100)};
    EXPECT(paf::MakeTextGlow(solid).pixels[(32 * 64 + 32) * 4 + 3] == 255);
    std::ranges::fill(solid.pixels, std::uint8_t{20});
    EXPECT(std::abs(paf::MakeTextGlow(solid).pixels[(32 * 64 + 32) * 4 + 3] - 80) <= 1);
}

void TestText(const std::filesystem::path& firmware) {
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/explore_plugin_full.rco"));
    EXPECT(rco.has_value());
    if (!rco) return;
    EXPECT(rco->Text(1, "msg_setting") == std::u16string(u"Settings"));
    EXPECT(rco->Text(2, "msg_user") == std::u16string(u"Utilisateurs"));
    EXPECT(rco->Text(1, "msg_psn") == std::u16string(u"PlayStation\u2122Network"));
    EXPECT(!rco->Text(1, "msg_sett"));
    EXPECT(!rco->Text(99, "msg_user"));

    const platform::PathResolver paths(firmware, {});
    const auto font = paf::PhFont::Open(paths);
    EXPECT(font.has_value());
    if (!font) return;
    // The firmware's own table for font 5 (0x6FB2F4) at 64 pixels.
    EXPECT((*font)->ascent() * 64.0f == 66.875f);
    EXPECT((*font)->line_height() * 64.0f == 86.59375f);

    // Square is 26 by 23 in the file, and L1 is wider.
    const auto buttons = (*font)->DrawLine(u"\uF882 + \uF888: Delete All", 23.0f);
    EXPECT(buttons.has_value() && buttons->pictures.size() == 2);
    if (buttons && buttons->pictures.size() == 2) {
        const auto& [square, l1] = std::tie(buttons->pictures[0], buttons->pictures[1]);
        EXPECT(square.image->width == 26 && square.image->height == 23);
        EXPECT(square.image->pixels.size() == 26 * 23 * 4);
        EXPECT(square.size.x == 26.0f && square.size.y == 23.0f);
        EXPECT(l1.image->width == 34);
        EXPECT(l1.centre.x > square.centre.x + square.size.x);
        EXPECT(square.centre.y == buttons->centre.y);
    }

    const auto line = (*font)->DrawLine(u"Settings", 21.0f);
    EXPECT(line.has_value());
    if (!line) return;
    const gfx::Image& image = line->image;
    EXPECT(image.height == 30);  // 22 above the baseline, 7 below, 1 spare
    EXPECT(image.width > 60 && image.width < 100);
    // Whole pixels, so that text is not blurred.
    const float left = line->centre.x - static_cast<float>(image.width) / 2;
    EXPECT(left == std::floor(left));
    EXPECT(line->centre.y + static_cast<float>(image.height) / 2 == 22.0f);
    int strongest = 0;
    bool border_clear = true;
    for (std::uint32_t y = 0; y < image.height; ++y) {
        for (std::uint32_t x = 0; x < image.width; ++x) {
            const int alpha = image.pixels[(y * image.width + x) * 4 + 3];
            strongest = std::max(strongest, alpha);
            if (y == 0 || y + 1 == image.height) border_clear = border_clear && alpha == 0;
        }
    }
    EXPECT(strongest > 200 && border_clear);
    EXPECT((*font)->DrawLine(u"", 21.0f).has_value());
    EXPECT((*font)->DrawLine(u"\uFFFF\n\u3042", 21.0f).has_value());
    EXPECT(!(*font)->DrawLine(u"A", 0.0f));

    using Lines = std::vector<std::u16string>;
    const auto lines = [&](std::u16string_view text, float width) {
        return (*font)->BreakLines(text, 18.0f, width).value_or(Lines{u"failed"});
    };
    EXPECT(lines(u"one two\nthree", 0.0f) == (Lines{u"one two", u"three"}));
    EXPECT(lines(u"", 100.0f).empty());
    EXPECT(lines(u"aaaaa bbbbb", 70.0f) == (Lines{u"aaaaa ", u"bbbbb"}));
    EXPECT(lines(u"aaaaa    bbbbb", 70.0f).back() == u"bbbbb");  // no line starts with spaces
    EXPECT(lines(u"\u3042\u3042\u3042\u3002", 55.0f) ==
           (Lines{u"\u3042\u3042", u"\u3042\u3002"}));  // a full stop stays with its word
    EXPECT(lines(u"WWWW", 1.0f).size() == 4);
    std::u16string joined;
    for (const auto& part : lines(u"The quick brown fox jumps over it.", 90.0f)) joined += part;
    EXPECT(joined == u"The quick brown fox jumps over it.");

    // A description: its top left corner is the position, and lines are 18 + 3
    // apart. A title is centred on its position by its size, not its glyphs.
    const auto block = (*font)->DrawLines(
        u"a\nb", {.size = 18.0f, .anchor = paf::anchor::Left | paf::anchor::Top,
                  .line_spacing = 3.0f});
    EXPECT(block && block->size() == 2);
    if (!block || block->size() != 2) return;
    const auto top = [](const paf::TextImage& image) {
        return image.centre.y + static_cast<float>(image.image.height) / 2;
    };
    EXPECT(top((*block)[0]) == 0.0f && top((*block)[1]) == -21.0f);
    EXPECT((*block)[0].centre.x == static_cast<float>((*block)[0].image.width) / 2 - 1.0f);
    // Its last pixel but the border ends at the position.
    const auto right = (*font)->DrawLines(
        u"12:05 PM", {.size = 26.0f, .anchor = paf::anchor::Right | paf::anchor::Baseline});
    EXPECT(right && right->size() == 1 &&
           right->front().centre.x + static_cast<float>(right->front().image.width) / 2 == 1.0f);
    const auto title = (*font)->DrawLines(u"Title", {.size = 32.0f, .anchor = paf::anchor::Left});
    EXPECT(title && title->size() == 1 && top((*title)[0]) == 16.0f);
}

// Every string and texture the Settings rows use exists, and every category file parses.
// The rows of a console with nothing on it, and which one loads first.
void TestCategoryRows(const std::filesystem::path& firmware) {
    std::map<std::string, xmbml::Document, std::less<>> files;
    const auto load = [&](std::string_view name) -> const xmbml::Document* {
        if (const auto found = files.find(name); found != files.end()) return &found->second;
        auto document = xmbml::Document::Parse(
            ReadFile(firmware / "vsh/resource/explore/xmb" / std::string(name)));
        EXPECT(document.has_value());
        return document ? &files.emplace(std::string(name), std::move(*document)).first->second
                        : nullptr;
    };
    const struct {
        const char* name;
        std::vector<std::string> types;
        std::string first;
    } expected[] = {
        {"user", {"xmlpoweroff", "user"}, "xmlpoweroff"},
        {"photo", {"module-action", "xmlhakoniwa", "xmlplaylist"}, "xmlhakoniwa"},
        {"music", {"module-action", "xmlplaylist"}, "module-action"},
        {"video", {"xmlbddatamgmt", "module-action", "xmleditingvideo"}, "xmleditingvideo"},
        {"tv", {}, ""},
        {"game",
         {"xmlpsp2appdata", "folder-pixmap", "xmlmcutility", "xmlsavedata-psp", "xmlsavedata-ps3",
          "xmlwelcome"},
         "xmlwelcome"},
        {"network", {"xmlwebbrowser", "xmlpremo", "xmlwebbrowser", "module-action"},
         "xmlwebbrowser"},
        {"psn", {"xmlnpsignup", "xmlwelcome", "xmltrophy", "xmlplus", "xmlnpsignup"},
         "xmlwelcome"},
        {"friend", {}, ""},
    };
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/explore_plugin_full.rco"));
    EXPECT(rco.has_value());
    const auto short_type = [](const explore::Row& row) {
        return row.type.substr(row.type.find('/') + 1);
    };
    explore::Console people;
    people.people = {{.id = "1", .name = "User", .avatar = "", .logged_in = true},
                     {.id = "2", .name = "Two", .avatar = "", .logged_in = false}};
    const auto users = explore::ReadCategory("category_user.xml#root", load, people);
    EXPECT(users.size() == 3 && users[1].rows.size() == 1 && users[2].rows.size() == 2);
    if (users.size() == 3 && users[2].rows.size() == 2) {
        EXPECT(users[1].rows[0].attribute("id").empty());
        EXPECT(users[2].rows[0].attribute("name") == "User");
        EXPECT(users[2].rows[0].attribute("logged_in") == "1");
        EXPECT(users[2].rows[1].attribute("logged_in").empty());
    }
    for (const auto& category : expected) {
        const auto segments = explore::ReadCategory(
            std::format("category_{}.xml#root", category.name), load, explore::Console{});
        std::vector<std::string> types;
        for (const auto& segment : segments) {
            for (const auto& row : segment.rows) {
                types.push_back(short_type(row));
                const auto title = row.attribute("title_rsc");
                EXPECT(title.empty() || (rco && rco->Text(1, title)));
            }
        }
        EXPECT(types == category.types);
        std::string first;
        for (const std::size_t i : explore::LoadOrder(segments)) {
            if (first.empty() && !segments[i].rows.empty()) first = short_type(segments[i].rows[0]);
        }
        EXPECT(first == category.first);
    }
    for (const char* name : {"hakoniwa.png", "yourchannels.png"}) {
        EXPECT(paf::ReadPng(ReadFile(firmware / "vsh/resource/explore/icon" / name)).has_value());
    }
    for (const char* name : {"item_tex_ps_store", "tex_ps_plus_invitation", "tex_Sign_Up"}) {
        EXPECT(rco && rco->Find(paf::Rco::Texture, name));
    }
}

void TestCategories(const std::filesystem::path& firmware) {
    const auto rco =
        paf::Rco::Parse(ReadFile(firmware / "vsh/resource/category_setting_plugin.rco"));
    EXPECT(rco.has_value());
    if (rco) {
        for (const auto* row : category_setting::RetailSettings(category_setting::kTargetJapan, false)) {
            EXPECT(rco->Text(1, row->title) && rco->Text(1, row->description));
            EXPECT(row->icon || rco->Find(paf::Rco::Texture, "tex_edy"));
        }
    }
    int files = 0;
    for (const auto& entry :
         std::filesystem::directory_iterator(firmware / "vsh/resource/explore/xmb")) {
        const auto document = xmbml::Document::Parse(ReadFile(entry.path()));
        if (!document) std::printf("%s: %s\n", entry.path().string().c_str(), document.error().c_str());
        EXPECT(document && !document->views().empty());
        ++files;
    }
    EXPECT(files > 20);
}

void TestGim(const paf::Rco& rco) {
    const paf::Rco::Node* const node = rco.Find(paf::Rco::Texture, "tex_psn");
    EXPECT(node);
    if (!node) return;
    const auto file = rco.TextureData(*node);
    EXPECT(file.has_value());
    if (!file) return;
    const auto image = paf::ReadGim(*file);
    EXPECT(image && image->width == 128 && image->height == 128 && image->levels == 1);
    if (image) {
        EXPECT(image->pixels.size() == 128 * 128 * 4);
        // The corner is transparent blue (0, 106, 182), stored B, G, R, A.
        EXPECT(image->pixels[0] == 182 && image->pixels[1] == 106 && image->pixels[2] == 0 &&
               image->pixels[3] == 0);
    }
    // Damage must be reported, never crash.
    for (std::size_t size = 0; size < 0x90; ++size) {
        EXPECT(!paf::ReadGim(std::span(*file).first(size)));
    }
}

// Every move from every key as the original code makes them, run in an interpreter.
struct KeyMoves {
    int row, column, up, down, left, right;
};
constexpr KeyMoves kEnglishMoves[] = {
    {0, 0, 57, 10, 9, 1}, {0, 1, 58, 11, 0, 2}, {0, 2, 59, 12, 1, 3}, {0, 3, 60, 13, 2, 4},
    {0, 4, 61, 14, 3, 5}, {0, 5, 62, 15, 4, 6}, {0, 6, 63, 16, 5, 7}, {0, 7, 63, 17, 6, 8},
    {0, 8, 64, 18, 7, 9}, {0, 9, 64, 19, 8, 0}, {1, 0, 0, 20, 19, 11}, {1, 1, 1, 21, 10, 12},
    {1, 2, 2, 22, 11, 13}, {1, 3, 3, 23, 12, 14}, {1, 4, 4, 24, 13, 15}, {1, 5, 5, 25, 14, 16},
    {1, 6, 6, 26, 15, 17}, {1, 7, 7, 27, 16, 18}, {1, 8, 8, 28, 17, 19}, {1, 9, 9, 29, 18, 10},
    {2, 0, 10, 30, 29, 21}, {2, 1, 11, 31, 20, 22}, {2, 2, 12, 32, 21, 23}, {2, 3, 13, 33, 22, 24},
    {2, 4, 14, 34, 23, 25}, {2, 5, 15, 35, 24, 26}, {2, 6, 16, 36, 25, 27}, {2, 7, 17, 37, 26, 28},
    {2, 8, 18, 38, 27, 29}, {2, 9, 19, 39, 28, 20}, {3, 0, 20, 50, 39, 31}, {3, 1, 21, 51, 30, 32},
    {3, 2, 22, 52, 31, 33}, {3, 3, 23, 53, 32, 34}, {3, 4, 24, 54, 33, 35}, {3, 5, 25, 54, 34, 36},
    {3, 6, 26, 55, 35, 37}, {3, 7, 27, 55, 36, 38}, {3, 8, 28, 56, 37, 39}, {3, 9, 29, 56, 38, 30},
    {5, 0, 30, 57, 56, 51}, {5, 1, 31, 58, 50, 52}, {5, 2, 32, 59, 51, 53}, {5, 3, 33, 60, 52, 54},
    {5, 4, 35, 62, 53, 55}, {5, 5, 35, 62, 53, 55}, {5, 6, 37, 63, 54, 56}, {5, 7, 37, 63, 54, 56},
    {5, 8, 39, 64, 55, 50}, {5, 9, 39, 64, 55, 50}, {6, 0, 50, 0, 66, 58}, {6, 1, 51, 1, 57, 59},
    {6, 2, 52, 2, 58, 60}, {6, 3, 53, 3, 59, 61}, {6, 4, 54, 4, 60, 62}, {6, 5, 54, 5, 61, 63},
    {6, 6, 55, 6, 62, 64}, {6, 7, 55, 7, 62, 64}, {6, 8, 56, 8, 63, 65}, {6, 9, 56, 9, 63, 65},
    {6, 10, 65, 65, 64, 66}, {6, 11, 66, 66, 65, 57},
};
constexpr KeyMoves kNumbersMoves[] = {
    {0, 7, 63, 17, 9, 8}, {0, 8, 64, 18, 7, 9}, {0, 9, 64, 19, 8, 7}, {1, 7, 7, 27, 19, 18},
    {1, 8, 8, 28, 17, 19}, {1, 9, 9, 29, 18, 17}, {2, 7, 17, 55, 29, 28}, {2, 8, 18, 38, 27, 29},
    {2, 9, 19, 56, 28, 27}, {3, 8, 28, 56, 38, 38}, {5, 0, 57, 57, 56, 51}, {5, 1, 58, 58, 50, 52},
    {5, 2, 59, 59, 51, 53}, {5, 3, 60, 60, 52, 54}, {5, 4, 62, 62, 53, 55}, {5, 5, 62, 62, 53, 55},
    {5, 6, 27, 63, 54, 56}, {5, 7, 27, 63, 54, 56}, {5, 8, 38, 64, 55, 50}, {5, 9, 38, 64, 55, 50},
    {6, 0, 50, 50, 66, 58}, {6, 1, 51, 51, 57, 59}, {6, 2, 52, 52, 58, 60}, {6, 3, 53, 53, 59, 61},
    {6, 4, 54, 54, 60, 62}, {6, 5, 54, 54, 61, 63}, {6, 6, 55, 55, 62, 64}, {6, 7, 55, 7, 62, 64},
    {6, 8, 56, 8, 63, 65}, {6, 9, 56, 9, 63, 65}, {6, 10, 65, 65, 64, 66}, {6, 11, 66, 66, 65, 57},
};

void TestKeyMap() {
    using osk::Layout;
    using paf::Keycode;
    EXPECT(osk::Character(Layout::English, false, 24) == u'g');
    EXPECT(osk::Character(Layout::English, true, 39) == u'/');
    EXPECT(osk::Character(Layout::Accent, false, 27) == u'\u0153');
    EXPECT(osk::Character(Layout::Url, false, 39) == u'_');
    EXPECT(osk::Character(Layout::Numbers, false, 38) == u'0');
    EXPECT(!osk::IsUsable(Layout::Numbers, 0) && !osk::IsUsable(Layout::English, 40));
    EXPECT(osk::Symbols(Layout::English).size() == 32 && osk::Symbols(Layout::Accent).size() == 58);

    const auto check = [](Layout layout, std::span<const KeyMoves> moves) {
        for (const KeyMoves& move : moves) {
            const std::pair<Keycode, int> wanted[] = {{Keycode::Up, move.up},
                                                      {Keycode::Down, move.down},
                                                      {Keycode::Left, move.left},
                                                      {Keycode::Right, move.right}};
            for (const auto& [direction, key] : wanted) {
                osk::KeyFocus focus;
                focus.Place(move.row, move.column);
                focus.Move(direction, layout, false);
                EXPECT(focus.key() == key);
            }
        }
    };
    check(Layout::English, kEnglishMoves);
    check(Layout::Numbers, kNumbersMoves);

    // Back from a wide key to the column it was entered from.
    osk::KeyFocus focus;
    EXPECT(focus.Move(Keycode::Down, Layout::English, false) && focus.key() == 34);
    EXPECT(focus.Move(Keycode::Down, Layout::English, false) && focus.key() == osk::kDelete);
    EXPECT(focus.Move(Keycode::Up, Layout::English, false) && focus.key() == 34);
    // A held button does not go around.
    focus.Place(2, 9);
    EXPECT(!focus.Move(Keycode::Right, Layout::English, true) && focus.key() == 29);
    EXPECT(focus.Move(Keycode::Right, Layout::English, false) && focus.key() == 20);
    // Off the keys that the layout does not have.
    focus.Check(Layout::Numbers);
    EXPECT(focus.key() == 18);
}

void TestSymbolPalette() {
    using paf::Keycode;
    osk::SymbolFocus few(32);
    EXPECT(few.rows() == 5 && few.visible() == 5);
    EXPECT(few.Move(Keycode::Up, false) && few.current() == 28);
    EXPECT(few.Move(Keycode::Left, false) && few.current() == 31);
    EXPECT(few.Move(Keycode::Right, false) && few.current() == 28);
    EXPECT(!few.Move(Keycode::Down, true) && few.Move(Keycode::Down, false) && few.current() == 0);
    // Column 6 has nothing in the last row.
    EXPECT(few.Move(Keycode::Left, false) && few.Move(Keycode::Up, false) && few.current() == 27);

    osk::SymbolFocus many(58);
    EXPECT(many.rows() == 9 && many.visible() == 7);
    many.Move(Keycode::Left, false);
    for (int i = 0; i < 8; ++i) many.Move(Keycode::Down, true);
    // The last row ends before this column, so it stays in the one above.
    EXPECT(many.first() == 2 && many.current() == 55);
}

void TestEditBox(const std::filesystem::path& firmware, const paf::LayoutTable& table) {
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/user_plugin.rco"));
    const auto* const node = rco ? rco->Find(paf::Rco::EditBox, "create_title_user_name") : nullptr;
    EXPECT(node);
    if (!node) return;
    paf::PhEditBox box(*node, table);
    box.SetLimit(5);
    box.SetText(u"abc");
    box.BeginEdit();
    EXPECT(box.caret() == 3 && !box.MoveCaret(1));
    EXPECT(box.MoveCaret(-1) && box.Insert(u'X') && box.text() == u"abXc" && box.caret() == 3);
    EXPECT(box.Backspace() && box.text() == u"abc" && box.caret() == 2);
    box.OnCharacter(u'1');
    box.OnCharacter(u'2');
    EXPECT(!box.Insert(u'3') && box.text() == u"ab12c");
    EXPECT(box.DeleteAll() && !box.DeleteAll() && !box.Backspace() && box.caret() == 0);
    // Two halves of one character go together.
    box.SetText(u"a\U0001F600");
    EXPECT(box.MoveCaret(1) == false && box.Backspace() && box.text() == u"a");
    box.OnCharacter(27);
    EXPECT(!paf::PhEditBox::Editing() && box.text() == u"abc");
    // With a title, a window shows the text. The marks stand for it there too.
    box.SetTitle(u"Title");
    box.SetHidden(true);
    box.BeginEdit();
    EXPECT(box.caret_shown() && box.Insert(u'd') && box.shown() == u"****");
    box.EndEdit(true);
    EXPECT(!box.caret_shown() && box.text() == u"abcd");

    // The box is where the anchor puts it: this one around its position, and on the page
    // for signing in the ID above and the password below.
    const auto top = [&](const paf::PhEditBox& drawn) {
        std::vector<gfx::Draw> draws;
        paf::DrawContext context{draws, 1920, 1080, {}, {}, {}};
        drawn.DrawAt(context, {});
        return drawn.corner().y - drawn.position().y;
    };
    EXPECT(top(box) == box.height() * 0.5f);
    const auto pages = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/npsignin_plugin.rco"));
    for (const auto& [name, up] : {std::pair{"edit_box_npsignin_id_email", 30.0f},
                                   {"edit_box_npsignin_password", 0.0f}}) {
        const auto* const found = pages ? pages->Find(paf::Rco::EditBox, name) : nullptr;
        EXPECT(found && top(paf::PhEditBox(*found, table)) == up);
    }
}

void TestMask(const std::filesystem::path& firmware) {
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/oskfullkeypanel_plugin.rco"));
    // This file is not packed, so its texts are in one plain table.
    EXPECT(rco && rco->Text(1, "msg_prediction") == u"Prediction");
    EXPECT(rco && !rco->Text(1, "msg_missing"));
    const auto* const node = rco ? rco->Find(paf::Rco::Texture, "MODE_GUIDE_ALPHABET") : nullptr;
    EXPECT(node);
    if (!node) return;
    const auto image = paf::ReadGim(rco->TextureData(*node).value_or(std::vector<std::uint8_t>{}));
    EXPECT(image && image->width == 29 && image->height == 30);
    if (!image) return;
    int clear = 0, solid = 0;
    for (std::size_t i = 0; i < image->pixels.size(); i += 4) {
        EXPECT(image->pixels[i] == 255 && image->pixels[i + 1] == 255 && image->pixels[i + 2] == 255);
        clear += image->pixels[i + 3] == 0;
        solid += image->pixels[i + 3] == 255;
    }
    EXPECT(clear > 100 && solid > 20);
}

void TestQrc(const std::filesystem::path& firmware) {
    const auto folder = firmware / "vsh/resource/qgl";
    for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        if (entry.path().extension() != ".qrc") continue;
        const auto qrc = cxml::Qrc::Parse(ReadFile(entry.path()));
        if (!qrc) std::printf("%s: %s\n", entry.path().string().c_str(), qrc.error().c_str());
        EXPECT(qrc && qrc->size() > 0);
    }
    const auto file = ReadFile(folder / "icontex.qrc");
    const auto icons = cxml::Qrc::Parse(file);
    EXPECT(icons && icons->size() == 71);
    if (icons) {
        for (int i = 1; i <= 70; ++i) {
            const auto* icon = icons->Find(std::to_string(i) + "n");
            EXPECT(icon && icon->size() == 87508);
        }
    }
    // Damage must be reported, never crash.
    for (std::size_t size = 0; size < 64; ++size) {
        EXPECT(!cxml::Qrc::Parse(std::span(file).first(size)));
    }
    EXPECT(!cxml::Qrc::Parse(std::span(file).first(file.size() / 2)));

    const auto shared = cxml::Qrc::Parse(ReadFile(folder / "icons.qrc"));
    EXPECT(shared.has_value());
    if (!shared) return;
    for (const char* set : {"night", "yoake", "day", "higure"}) {
        const auto* menu = shared->Find(std::string("override/") + set + "/ICONS.mnu");
        custom_render::IconSettings settings;
        EXPECT(menu && settings.Apply(*menu));
        EXPECT(Near(settings[custom_render::Setting::Expose], 1.1574f));
    }
}

std::tm Date(int month, int day, int hour) {
    std::tm date{};
    date.tm_year = 126;
    date.tm_mon = month - 1;
    date.tm_mday = day;
    date.tm_hour = hour;
    return date;
}

void TestScene(const std::filesystem::path& firmware) {
    using namespace custom_render;
    const auto lines = cxml::Qrc::Parse(ReadFile(firmware / "vsh/resource/qgl/lines.qrc"));
    EXPECT(lines.has_value());
    if (!lines) return;
    const auto sets = SceneSettings::LoadSets(*lines);
    EXPECT(sets.has_value());
    if (!sets) return;
    constexpr float kFrame = 1.0f / 60.0f;

    // Black at first, then the settings of the hour ease in over five seconds.
    const std::tm noon = Date(8, 15, 12);
    Scene scene(*sets, noon);
    EXPECT(scene.fade() == 0.0f);
    EXPECT(scene.moment().serial == 1 && scene.moment().month == 8);
    EXPECT(Near(scene.moment().day_fraction, 0.5f));
    scene.Fade(1.0f, 1.0f);
    for (int i = 0; i < 6 * 60; ++i) scene.Advance(kFrame, noon);
    EXPECT(Near(scene.fade(), 1.0f));
    const SceneSettings& day = sets->find("override/day")->second;
    EXPECT(Near(scene.settings()[Param::Exposure], day[Param::Exposure], 1e-3f));
    EXPECT(scene.moment().serial > 1);  // the clock ticks from here

    const BackdropClocks clocks = ClocksAt(day, scene.moment());
    EXPECT(Near(clocks.day_time, 1200.0f, 0.1f) && Near(clocks.night_time, 0.0f, 0.1f));
    EXPECT(clocks.this_month == 7 && clocks.next_month == 8);

    const GlareWeights glare = GlareAt(day);
    float levels = 0.0f;
    for (const float level : glare.levels) levels += level;
    EXPECT(Near(levels, day[Param::GlareLevel] * day[Param::GlareLevel]));
    for (int channel = 0; channel < 3; ++channel) {
        float sum = glare.blur[0][channel];
        for (int tap = 1; tap < GlareWeights::kTaps; ++tap) sum += 2.0f * glare.blur[tap][channel];
        EXPECT(Near(sum, 1.0f));
    }

    // The user's colour is noon on the first of its month, over a second.
    const std::tm night = Date(8, 15, 23);
    const auto advance = [&](float seconds) {
        for (float t = 0.0f; t < seconds; t += kFrame) scene.Advance(kFrame, night);
    };
    advance(2.5f);
    EXPECT(scene.moment().month == 8 && scene.cycle_day_fraction() > 0.9f);
    scene.SetColour(5, night);
    EXPECT(scene.moment().month == 5 && scene.moment().day == 1);
    EXPECT(scene.moment().day_fraction == 0.5f && scene.moment().seconds == 1.0f);
    EXPECT(!Near(scene.settings()[Param::Exposure], day[Param::Exposure], 1e-3f));
    advance(2.5f);
    EXPECT(Near(scene.settings()[Param::Exposure], day[Param::Exposure], 1e-3f));
    EXPECT(scene.moment().month == 5);
    scene.SetColour(13, night);
    EXPECT(scene.moment().month == 8);
    // It waits for the start to end.
    Scene starting(*sets, night);
    starting.SetColour(5, night);
    EXPECT(starting.moment().month == 8);
    for (int i = 0; i < 7 * 60; ++i) starting.Advance(kFrame, night);
    EXPECT(starting.moment().month == 5);

    // A flat sheet in place of the firmware's own start, which is not in dev_flash.
    Wave::Start start{};
    for (int i = 0; i < Wave::kPoints; ++i) {
        start.positions[i] = {static_cast<float>(i % Wave::kLines) / 9.0f - 1.0f, 0.0f,
                              static_cast<float>(i / Wave::kLines) / 9.0f - 1.0f};
    }
    Wave wave(start);
    Particles particles;
    constexpr double kAspect = 16.0 / 9.0;
    for (int i = 0; i < 10 * 60; ++i) {
        wave.Advance(day, kFrame, kAspect);
        particles.Advance(day, wave, kFrame, kAspect, 1080);
    }
    // Every vertex went through the scene's projection, near 0.1 and far 1000.
    bool projected = true;
    for (const Wave::Vertex& v : wave.mesh()) {
        projected &= Near(v.position[2], 1.0002f * v.position[3] - 0.20002f, 2e-3f);
    }
    EXPECT(projected);
    EXPECT(!particles.records().empty() && particles.records().size() < Particles::kPool);
    bool finite = true;
    for (const Particles::Record& record : particles.records()) {
        for (const float value : record.position) finite &= std::isfinite(value);
        for (const float value : record.rotation) finite &= std::isfinite(value);
    }
    EXPECT(finite);

    // The same start gives the same wave.
    Wave again(start);
    for (int i = 0; i < 10 * 60; ++i) again.Advance(day, kFrame, kAspect);
    EXPECT(std::ranges::equal(wave.points(), again.points()));
    EXPECT(!Wave::ReadStart(std::vector<std::uint8_t>(100)));
}

void TestBezier() {
    // Three captures of the console: the footer's linear progress and the glow's
    // alpha, which runs the other way along the curve.
    constexpr raf::Vec4 kGlow{0.1f, 0.0f, 0.1f, 1.0f};
    for (const auto& [footer, glow] :
         {std::pair{0.3333f, 0.6914f}, {0.5903f, 0.4179f}, {0.9452f, 0.0550f}}) {
        EXPECT(Near(1.0f - raf::Bezier(footer, kGlow), glow, 2e-4f));
    }
    constexpr raf::Vec4 kFade{0.8f, 0.0f, 0.8f, 1.0f};
    EXPECT(Near(raf::Bezier(0.0f, kFade), 0.0f, 1e-6f));
    EXPECT(Near(raf::Bezier(1.0f, kFade), 1.0f, 1e-5f));
}

// The expected values were captured from a console.
// A clip of `blocks` ADPCM blocks per channel, all of them at about `level`/8 of
// full volume.
std::shared_ptr<const paf::SoundClip> SteadyClip(int channels, int blocks, std::uint8_t level = 4) {
    auto clip = std::make_shared<paf::SoundClip>();
    for (int c = 0; c < channels; ++c) {
        auto& data = clip->channels.emplace_back();
        for (int i = 0; i < blocks; ++i) {
            data.insert(data.end(), {0, 0});
            data.insert(data.end(), 14, static_cast<std::uint8_t>(level * 0x11));
        }
    }
    return clip;
}

void TestSoundOutput() {
    constexpr float kLevel = 4.0f * 4096.0f / 32767.0f;
    const auto mix = [](paf::SoundOutput& output, std::size_t frames) {
        std::vector<float> samples(frames * static_cast<std::size_t>(output.channels()), 9.0f);
        output.Mix(samples);
        return samples;
    };

    {  // Prediction: 60/64 of the last sample, low half of each byte first.
        auto clip = std::make_shared<paf::SoundClip>();
        clip->channels.emplace_back(16);
        clip->channels[0][0] = 0x10;
        clip->channels[0][2] = 0xF1;
        paf::SoundOutput output;
        output.Play(clip, 1.0f);
        const auto s = mix(output, 30);
        EXPECT(Near(s[0], 4096.0f / 32767.0f) && Near(s[1], s[0]));
        EXPECT(Near(s[2], (3840.0f - 4096.0f) / 32767.0f) && Near(s[4], -240.0f / 32767.0f));
        EXPECT(s[56] == 0.0f && output.playing() == 0);
    }
    {  // One channel of a stereo clip goes to each side, and to no other speaker.
        auto clip = std::make_shared<paf::SoundClip>(*SteadyClip(2, 2));
        clip->channels[1] = SteadyClip(1, 2, 2)->channels[0];
        paf::SoundOutput output;
        output.SetChannels(6);
        output.Play(clip, 1.0f);
        EXPECT(output.playing() == 2);
        const auto s = mix(output, 10);
        EXPECT(Near(s[0], kLevel) && Near(s[1], kLevel / 2) && s[2] == 0.0f && s[5] == 0.0f);
    }
    {  // Playing it again fades the first copy out within 224 samples.
        const auto clip = SteadyClip(2, 100);
        paf::SoundOutput output;
        output.Play(clip, 1.0f);
        mix(output, 100);
        output.Play(clip, 1.0f);
        EXPECT(output.playing() == 4);
        const auto s = mix(output, 300);
        EXPECT(Near(s[0], 2 * kLevel) && s[200] < s[0] && s[200] > kLevel);
        EXPECT(Near(s[2 * 224], kLevel) && output.playing() == 2);
    }
    {  // Two copies of a mono clip may sound at once.
        const auto clip = SteadyClip(1, 100);
        paf::SoundOutput output;
        for (int i = 0; i < 3; ++i) output.Play(clip, 1.0f);
        mix(output, 300);
        EXPECT(output.playing() == 2);
    }
    {  // Eight voices, and no more.
        paf::SoundOutput output;
        for (int i = 0; i < 5; ++i) output.Play(SteadyClip(2, 1), 1.0f);
        EXPECT(output.playing() == 8);
        mix(output, 29);
        EXPECT(output.playing() == 0);
    }
    {  // Turning the sound off counts.
        paf::SoundOutput output;
        output.Enable(true);
        output.Enable(false);
        output.Enable(false);
        output.Enable(true);
        output.Play(SteadyClip(1, 1), 1.0f);
        EXPECT(output.playing() == 0);
        output.Enable(true);
        output.Play(SteadyClip(1, 1), 1.0f);
        EXPECT(output.playing() == 1);
    }
}

void TestSounds(const std::filesystem::path& firmware) {
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/system_plugin.rco"));
    EXPECT(rco.has_value());
    if (!rco) return;
    int sounds = 0;
    for (const paf::Rco::Node& node : rco->nodes()) {
        if (node.type != paf::Rco::Sound) continue;
        ++sounds;
        const auto channels = rco->SoundData(node);
        EXPECT(channels && channels->size() == (node.name == "snd_trophy" ? 1u : 2u));
        if (!channels) continue;
        auto clip = std::make_shared<paf::SoundClip>(std::move(*channels));
        EXPECT(clip->channels[0].size() % 16 == 0);
        paf::SoundOutput output;
        output.Play(clip, 1.0f);
        std::vector<float> samples(2 * (clip->channels[0].size() / 16 * 28 + 1));
        output.Mix(samples);
        const float peak = std::abs(*std::ranges::max_element(
            samples, {}, [](float sample) { return std::abs(sample); }));
        // The firmware's snd_error is silent.
        EXPECT(output.playing() == 0 && peak <= 1.0f && (peak > 0.01f) == (node.name != "snd_error"));
    }
    EXPECT(sounds == 9);

    for (const auto& [name, channels] : {std::pair{"stereo", 2}, std::pair{"multi", 6}}) {
        const auto file = ReadFile(firmware / std::format("vsh/resource/coldboot_{}.ac3", name));
        auto decoder = paf_ext::Ac3Decoder::Open(file);
        EXPECT(decoder && decoder->channels() == channels);
        if (!decoder) continue;
        std::vector<float> samples;
        int frames = 0;
        double energy = 0.0;
        while (decoder->Decode(samples)) {
            ++frames;
            for (std::size_t i = 0; i < samples.size(); i += static_cast<std::size_t>(channels)) {
                energy += samples[i] * samples[i];
            }
        }
        EXPECT(frames == 313);  // the whole file
        // The level of the left channel, as FFmpeg decodes it.
        const double level = std::sqrt(energy / (313.0 * paf_ext::Ac3Decoder::kFrameSize));
        EXPECT(Near(static_cast<float>(level), channels == 2 ? 0.01784f : 0.01679f, 2e-5f));
    }
}

void TestBootLogo(const std::filesystem::path& firmware) {
    raf::Player player(raf::Scene::Read(ReadFile(firmware / "vsh/resource/coldboot.raf")),
                       {1920.0f, 1080.0f});
    EXPECT(player.scene().actors.size() == 6);

    // 0.235118 of the way through the light's sweep.
    raf::Frame frame = player.FrameAt(1.5 + 0.235118 * 1.3, 1920, 1080);
    EXPECT(Near(frame.color[0], 0.235118f, 2e-4f));
    EXPECT(Near(frame.light[0], -0.444646f, 2e-4f) && Near(frame.light[1], 0.5f, 2e-4f) &&
           Near(frame.light[2], 0.0f, 2e-4f));
    EXPECT(Near(frame.attenuation[0], 0.023512f, 2e-4f) &&
           Near(frame.attenuation[1], 0.788394f, 2e-4f) &&
           Near(frame.attenuation[2], 3.08304f, 2e-4f));

    // The footer a third in, while the glow goes out.
    frame = player.FrameAt(3.3 + 0.3333 * 0.5, 1920, 1080);
    EXPECT(frame.planes.size() == 3);  // the HD versions only
    for (const raf::Plane& plane : frame.planes) {
        const std::string& id = player.scene().actors[plane.actor].id;
        const float alpha = id.starts_with("footer") ? 0.3333f : id.starts_with("blur") ? 0.6914f
                                                                                        : 1.0f;
        EXPECT(Near(plane.alpha, alpha, 2e-4f));
        EXPECT(plane.level == 0);
    }
    // Both fade together until the script ends, shortly after ShowGUI.
    EXPECT(player.FrameAt(5.0, 1920, 1080).planes.size() == 2 && player.Playing(5.0));
    EXPECT(player.FrameAt(5.6, 1920, 1080).planes.empty() && !player.Playing(5.6));
}

void TestColdBootAnimation(const std::filesystem::path& firmware) {
    const auto rco = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/custom_render_plugin.rco"));
    EXPECT(rco.has_value());
    if (!rco) return;
    const auto* const animation = rco->Find(paf::Rco::Animation, "anim_coldboot2");
    EXPECT(animation != nullptr);
    if (!animation) return;
    std::vector<std::string> events;
    for (const std::uint32_t child : animation->children) {
        const auto& step = rco->node(child);
        if (step.type == paf::Rco::AnimationEvent) events.push_back(rco->EventName(step));
    }
    EXPECT((events == std::vector<std::string>{"native:/anim_coldboot_BootBG2",
                                               "native:/anim_coldboot_NormalBG2",
                                               "native:/anim_coldboot_ShowGUI",
                                               "native:/anim_coldboot_Finished"}));
}

void TestFirmware(const std::filesystem::path& firmware) {
    {
        // Taken out of the firmware's plugin when it was installed.
        const auto table = ReadFile(firmware / "vsh/module/custom_render_plugin.wave");
        EXPECT(custom_render::Wave::ReadStart(table).has_value());
    }

    const auto etc = firmware / "vsh/etc";
    for (const auto& [height, spacing] :
         {std::pair{"1080", 200.0f}, {"720", 135.0f}, {"480", 80.0f}, {"272", 80.0f}}) {
        const auto table = paf::LayoutTable::Load(
            etc / (std::string("layout_grid_table_") + height + ".txt"),
            etc / (std::string("layout_factor_table_") + height + ".txt"));
        EXPECT(table.has_value());
        if (!table) continue;
        EXPECT(table->Factor(10) == spacing);
        // The 272 file has a blank line at entry 2584, where the console stops.
        const bool complete = table->Grid(2583) != 0.0f && table->Grid(4601) != 0.0f;
        EXPECT(complete == (std::string_view(height) != "272"));
    }

    int files = 0;
    int textures = 0;
    int widgets = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(firmware)) {
        if (entry.path().extension() != ".rco") continue;
        ++files;
        const auto rco = paf::Rco::Parse(ReadFile(entry.path()));
        if (!rco) {
            std::printf("%s: %s\n", entry.path().string().c_str(), rco.error().c_str());
            ++g_failures;
            continue;
        }
        for (const auto& node : rco->nodes()) {
            if (IsWidget(node.type)) {
                ++widgets;
                bool good = node.data.size() >= paf::WidgetAttributes::kSize;
                if (good) {
                    const auto a = paf::WidgetAttributes::Read(node);
                    for (const std::uint32_t id : a.position.ids) {
                        good = good && (id >> 16) < paf::LayoutTable::kFactorCount &&
                               (id & 0xFFFF) < paf::LayoutTable::kGridCount;
                    }
                    good = good && std::isfinite(a.position.authored.x) &&
                           std::isfinite(a.colour[3]) && std::isfinite(a.scale.x);
                }
                if (!good) {
                    std::printf("%s: widget %s (%#x) has bad attributes\n",
                                entry.path().string().c_str(), node.name.c_str(), node.type);
                    ++g_failures;
                }
            }
            if (node.type != paf::Rco::Texture) continue;
            ++textures;
            const auto data = rco->TextureData(node);
            const bool known = data && data->size() > 4 &&
                               ((*data)[0] == '.' || (*data)[0] == 0x89 || (*data)[0] == 0xFF);
            if (!known) {
                std::printf("%s: texture %s: %s\n", entry.path().string().c_str(),
                            node.name.c_str(), data ? "unknown image" : data.error().c_str());
                ++g_failures;
            }
        }
    }
    std::printf("firmware: %d resource files, %d textures, %d widgets\n", files, textures, widgets);
    EXPECT(widgets > 0);
    EXPECT(files == 122);
    EXPECT(textures == 3174);
    TestQrc(firmware);
    TestScene(firmware);
    TestBootLogo(firmware);
    TestSounds(firmware);
    TestColdBootAnimation(firmware);

    const auto xmb = paf::Rco::Parse(ReadFile(firmware / "vsh/resource/xmb_plugin_normal.rco"));
    EXPECT(xmb.has_value());
    if (!xmb) return;
    const auto* menu = xmb->Find(paf::Rco::XMenu, "xmenu");
    EXPECT(menu != nullptr);
    if (!menu) return;
    constexpr const char* lists[] = {"list_user", "list_sysconf", "list_photo", "list_music",
                                     "list_video", "list_tv", "list_game", "list_network",
                                     "list_psn", "list_friend"};
    EXPECT(menu->children.size() == std::size(lists));
    for (std::size_t i = 0; i < std::min(menu->children.size(), std::size(lists)); ++i) {
        EXPECT(xmb->node(menu->children[i]).name == lists[i]);
    }
    const auto table = paf::LayoutTable::Load(etc / "layout_grid_table_1080.txt",
                                              etc / "layout_factor_table_1080.txt");
    EXPECT(table.has_value());
    if (table) {
        TestStatusStrip(firmware, *xmb, *table);
        TestBar(*xmb, *menu, *table);
        TestList(*table);
        TestSubmenuList(*table);
        TestMenuList(firmware, *table);
    }
    TestSoundConfig(firmware);
    TestGim(*xmb);
    TestMask(firmware);
    if (table) TestEditBox(firmware, *table);
    TestText(firmware);
    TestCategories(firmware);
    TestCategoryRows(firmware);
}

std::vector<std::uint8_t> Hex(std::string_view text) {
    std::vector<std::uint8_t> out;
    for (std::size_t i = 0; i + 1 < text.size(); i += 2) {
        out.push_back(static_cast<std::uint8_t>(std::stoi(std::string(text.substr(i, 2)), nullptr, 16)));
    }
    return out;
}

template <typename Call>
bool Throws(Call&& call) {
    try {
        call();
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

void TestCrypto() {
    // NIST SP 800-38A F.5.1 and F.2.6, first two blocks of each.
    const auto plain = Hex("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51");
    auto data = Hex("874d6191b620e3261bef6864990db6ce9806f66b7970fdff8617187bb9fffdff");
    std::array<std::uint8_t, 16> counter;
    std::ranges::copy(Hex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff"), counter.begin());
    const auto key = Hex("2b7e151628aed2a6abf7158809cf4f3c");
    platform::ApplyAes128Ctr(std::span<const std::uint8_t, 16>(key), counter, data);
    EXPECT(data == plain);
    data = Hex("f58c4c04d6e5f1ba779eabfb5f7bfbd69cfc4e967edb808d679f777bc6702c7d");
    const auto long_key = Hex("603deb1015ca71be2b73aef0857d77811f352c073b6108d72d9810a30914dff4");
    const auto iv = Hex("000102030405060708090a0b0c0d0e0f");
    platform::DecryptAes256Cbc(std::span<const std::uint8_t, 32>(long_key),
                               std::span<const std::uint8_t, 16>(iv), data);
    EXPECT(data == plain);
    // RFC 2202, case 1.
    const std::vector<std::uint8_t> hmac_key(20, 0x0B);
    EXPECT(std::ranges::equal(platform::HmacSha1(hmac_key, Hex("4869205468657265")),
                              Hex("b617318655057264e28bc0b6fb378c8ef146be00")));
}

std::vector<std::uint8_t> TarOf(const std::string& name, char type, const std::string& data) {
    std::vector<std::uint8_t> tar(512 + (data.size() + 511) / 512 * 512 + 1024);
    std::ranges::copy(name, tar.begin());
    std::ranges::copy(std::format("{:011o}", data.size()), tar.begin() + 124);
    tar[156] = static_cast<std::uint8_t>(type);
    std::ranges::copy(std::string("ustar"), tar.begin() + 257);
    std::ranges::copy(data, tar.begin() + 512);
    return tar;
}

void TestUpdateFile() {
    const std::string one(64, 'A'), iv(32, '1');
    int files = 0;
    pup::ReadTar(TarOf("dev_flash/a.txt", '0', "hello"), [&](const pup::TarEntry& entry) {
        ++files;
        EXPECT(entry.name == "dev_flash/a.txt" && !entry.folder && entry.data.size() == 5);
    });
    EXPECT(files == 1);
    const auto ignore = [](const pup::TarEntry&) {};
    EXPECT(Throws([&] { pup::ReadTar(TarOf("a", '2', ""), ignore); }));  // a link
    auto cut = TarOf("a", '0', std::string(600, 'x'));
    cut.resize(1024);
    EXPECT(Throws([&] { pup::ReadTar(cut, ignore); }));

    // Damage must be reported, never crash.
    const std::vector<std::uint8_t> junk(4096, 0x53);
    EXPECT(Throws([&] { pup::Find(junk, pup::kVersion); }));
    EXPECT(Throws([&] { pup::OpenPackage(junk, pup::kPackageKeys); }));
    EXPECT(Throws([&] { pup::OpenPackage({}, pup::kPackageKeys); }));
}

}  // namespace

// With a dev_flash folder, checks the readers against it. Otherwise runs the
// tests that need no firmware.
void TestWideArea() {
    using gfx::Area;
    EXPECT((gfx::WideArea({1920, 1080}) == Area{0, 0, 1920, 1080}));
    EXPECT((gfx::WideArea({3440, 1440}) == Area{440, 0, 2560, 1440}));
    EXPECT((gfx::WideArea({1920, 1200}) == Area{0, 60, 1920, 1080}));
    EXPECT((gfx::WideArea({1366, 768}) == Area{0, 0, 1366, 768}));
    EXPECT((gfx::WideArea({0, 0}) == Area{}));
}

int main(int argc, char** argv) {
    if (argc > 1) {
        if (!std::filesystem::exists(std::filesystem::path(argv[1]) / "vsh/etc/version.txt")) {
            std::printf("no firmware in %s: start vsh once to install it\n", argv[1]);
            return 77;
        }
        TestFirmware(argv[1]);
    } else {
        TestFrameClock();
        TestWideArea();
        TestNavigationCurve();
        TestTimedCurves();
        TestKeyRepeat();
        TestPad();
        TestDateTime();
        TestParts();
        TestPlane();
        TestXmbml();
        TestPng();
        TestSelect();
        TestSettingList();
        TestPaths();
        TestKeyMap();
    TestSymbolPalette();
    TestCrypto();
        TestUpdateFile();
        TestRegistry();
        TestSettings();
    TestUtf16();
    TestUsers();
        TestDamagedRco();
        TestSoundOutput();
        TestDayPhases();
        TestSystemColour();
        TestIconSettings();
        TestMnu();
        TestSceneTables();
        TestBezier();
        TestPlugin(std::filesystem::absolute(argv[0]).parent_path());
    }
    if (g_failures) {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("all tests passed\n");
    return 0;
}
