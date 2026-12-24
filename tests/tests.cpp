#include "test_plugin.h"

#include "custom_render_plugin/icon_settings.h"
#include "cxml/qrc.h"
#include "paf/font.h"
#include "paf/gim.h"
#include "paf/job.h"
#include "paf/key_repeat.h"
#include "paf/layout_table.h"
#include "paf/module.h"
#include "paf/rco.h"
#include "paf/timer.h"
#include "paf/view.h"
#include "paf/xm_bar.h"
#include "platform/path_resolver.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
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
}

void TestPaths() {
    const platform::PathResolver paths("fw", "bin");
    EXPECT(paths.Resource("/dev_flash/vsh/etc/version.txt") ==
           std::filesystem::path("fw") / "vsh/etc/version.txt");
    EXPECT(!paths.Resource("/dev_flash/../secret"));
    EXPECT(!paths.Resource("/dev_flash//etc"));
    EXPECT(!paths.Resource("/dev_flash/C:/x"));
    EXPECT(!paths.Resource("/dev_hdd0/x"));
    EXPECT(!paths.Module("/dev_flash/vsh/etc/version.txt"));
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
    EXPECT(!bar.ScrollLeft(200.0f, clock));
    int moves = 0;
    bar.on_cursor_move = [&](int now, int before) { moves += now == 1 && before == 0; };
    bar.OnKeycode({paf::Keycode::Right, true, false}, clock);
    bar.OnKeycode({paf::Keycode::Right, false, false}, clock);
    EXPECT(moves == 1 && bar.current() == 1);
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

    // Removing a category closes the gap and keeps the selection.
    const std::string after = bar.list_name(6);
    bar.DeleteList(5);
    EXPECT(bar.count() == 9 && bar.current() == 0 && bar.list_name(5) == after);
    EXPECT(at(0, -395.0f) && at(5, 615.0f) && at(8, 1215.0f));
    while (bar.count() > 1) bar.DeleteList(0);
    bar.DeleteList(0);
    EXPECT(bar.count() == 1 && at(0, -395.0f));
}

// Names come from explore_plugin's resource and are drawn with the system font.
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

void TestFirmware(const std::filesystem::path& firmware) {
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
    if (table) TestBar(*xmb, *menu, *table);
    TestGim(*xmb);
    TestText(firmware);
}

}  // namespace

// With a dev_flash folder, checks the readers against it. Otherwise runs the
// tests that need no firmware.
int main(int argc, char** argv) {
    if (argc > 1) {
        TestFirmware(argv[1]);
    } else {
        TestFrameClock();
        TestNavigationCurve();
        TestTimedCurves();
        TestKeyRepeat();
        TestPaths();
        TestDamagedRco();
        TestDayPhases();
        TestIconSettings();
        TestPlugin(std::filesystem::absolute(argv[0]).parent_path());
    }
    if (g_failures) {
        std::printf("%d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("all tests passed\n");
    return 0;
}
