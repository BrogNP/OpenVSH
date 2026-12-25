#include "gfx/renderer.h"
#include "np/service.h"
#include "paf/controls.h"
#include "paf/custom_render.h"
#include "paf/font.h"
#include "paf/job.h"
#include "paf/key_repeat.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/sound.h"
#include "paf/timer.h"
#include "paf/view.h"
#include "paf/xm_bar.h"
#include "platform/audio.h"
#include "platform/console.h"
#include "platform/local_time.h"
#include "platform/path_resolver.h"
#include "platform/setup.h"
#include "platform/window.h"
#include "vsh/firmware.h"
#include "vsh/keyboard.h"
#include "vsh/option_menu.h"
#include "vsh/startup.h"
#include "xsetting/settings.h"
#include "xuser/users.h"

#include <charconv>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {

struct Options {
    std::filesystem::path firmware;
    std::filesystem::path update;  // a PUP to install first
    int frames = 0;  // 0 runs until the window closes
    bool show_layout = false;
    bool boot_sequence = true;
    bool sample_friends = false;
    std::string keys;
    std::optional<std::tm> time;
    std::filesystem::path sound_file;
};

constexpr const char* kUsage =
    "usage: vsh [<PS3UPDAT.PUP>] [--firmware <4.93 dev_flash folder>] [--frames <count>] [--show-layout]\n"
    "           [--keys <keys>] [--time <YYYY-MM-DDThh:mm>] [--skip-boot]\n"
    "           [--record-sound <file>] [--sample-friends]\n"
    "--show-layout draws a box where each category icon belongs.\n"
    "--keys presses L, R, U, D, X (cross), O (circle), T (triangle), S (square), [ (L1),\n"
    "] (R1), { (L2), } (R2), + (start) and - (select) in turn once the rows have\n"
    "loaded, for screenshots; a dot waits as long as a key.\n"
    "--time sets the clock, which decides the colours of the background.\n"
    "--skip-boot goes straight to the XMB.\n"
    "--record-sound writes what is played as raw 32-bit floats at 48 kHz, for checks.\n"
    "A 4.93 PUP is unpacked first and is then used from there on.\n"
    "Without --firmware, the folder comes from OPENVSH_FIRMWARE, then from an installed\n"
    "PUP, then from firmware.txt beside vsh.exe. With none of these, a setup window asks\n"
    "for a PUP.";

Options ParseOptions(int argc, char** argv, const std::filesystem::path& program_folder) {
    Options options;
    bool named = false;
    if (const char* folder = std::getenv("OPENVSH_FIRMWARE")) options.firmware = folder;
    for (int i = 1; i < argc; ++i) {
        const std::string_view name = argv[i];
        if (!name.starts_with("--") && options.update.empty()) {
            options.update = name;
            continue;
        }
        if (name == "--show-layout") {
            options.show_layout = true;
            continue;
        }
        if (name == "--sample-friends") {
            options.sample_friends = true;
            continue;
        }
        if (name == "--skip-boot") {
            options.boot_sequence = false;
            continue;
        }
        if ((name != "--firmware" && name != "--frames" && name != "--keys" &&
             name != "--time" && name != "--record-sound") || i + 1 == argc) {
            throw std::runtime_error(kUsage);
        }
        const std::string_view value = argv[++i];
        if (name == "--firmware") {
            options.firmware = value;
            named = true;
        } else if (name == "--record-sound") {
            options.sound_file = value;
        } else if (name == "--keys") {
            if (value.find_first_not_of("LRUDXOTS[]{}+-.") != value.npos) throw std::runtime_error(kUsage);
            options.keys = value;
        } else if (name == "--time") {
            std::istringstream text{std::string(value)};
            std::tm time{};
            if (!(text >> std::get_time(&time, "%Y-%m-%dT%H:%M"))) throw std::runtime_error(kUsage);
            options.time = time;
        } else if (const auto [end, error] =
                       std::from_chars(value.data(), value.data() + value.size(), options.frames);
                   error != std::errc{} || end != value.data() + value.size()) {
            throw std::runtime_error(kUsage);
        }
    }
    if (!options.update.empty()) {
        // Installed firmware is what follows, whatever OPENVSH_FIRMWARE says.
        if (!named) options.firmware.clear();
    } else if (options.firmware.empty()) {
        options.firmware = vsh::FindFirmware(program_folder);
    }
    return options;
}

// Every address and constant in this project comes from 4.93.
void CheckFirmware(const platform::PathResolver& resolver) {
    const auto path = resolver.Resource("/dev_flash/vsh/etc/version.txt");
    std::ifstream file(*path);
    std::string line;
    if (!std::getline(file, line)) throw std::runtime_error("cannot read " + path->string());
    if (!line.starts_with("release:04.93")) {
        throw std::runtime_error("firmware 4.93 is required, found \"" + line + "\"");
    }
}

paf::LayoutTable LoadLayout(const platform::PathResolver& resolver, const std::string& height) {
    const std::string base = "/dev_flash/vsh/etc/layout_";
    auto table = paf::LayoutTable::Load(*resolver.Resource(base + "grid_table_" + height + ".txt"),
                                        *resolver.Resource(base + "factor_table_" + height + ".txt"));
    if (!table) throw std::runtime_error(table.error());
    return std::move(*table);
}

// The button that --keys holds at this time.
std::uint32_t ScriptedButtons(std::string_view keys, float ms) {
    constexpr float kStartMs = 1500.0f, kKeyMs = 160.0f, kHeldMs = 80.0f;
    const float at = (ms - kStartMs) / kKeyMs;
    if (at < 0.0f || at >= static_cast<float>(keys.size())) return 0;
    const auto index = static_cast<std::size_t>(at);
    if ((at - static_cast<float>(index)) * kKeyMs > kHeldMs) return 0;
    switch (keys[index]) {
        case 'L': return paf::pad::Left;
        case 'R': return paf::pad::Right;
        case 'U': return paf::pad::Up;
        case 'D': return paf::pad::Down;
        case 'X': return paf::pad::Cross;
        case 'O': return paf::pad::Circle;
        case 'T': return paf::pad::Triangle;
        case 'S': return paf::pad::Square;
        case '[': return paf::pad::L1;
        case ']': return paf::pad::R1;
        case '{': return paf::pad::L2;
        case '}': return paf::pad::R2;
        case '+': return paf::pad::Start;
        case '-': return paf::pad::Select;
        default: return 0;
    }
}

// Boxes where the category icons belong.
std::vector<gfx::Marker> LayoutMarkers() {
    std::vector<gfx::Marker> markers;
    const paf::View* const view = paf::View::Find("xmb_plugin");
    const auto* bar = view ? dynamic_cast<paf::PhXmBar*>(view->FindWidget("xmenu")) : nullptr;
    if (!bar) return markers;
    for (int i = 0; i < bar->count(); ++i) {
        const paf::Vec3 centre = bar->IconPosition(i);
        const paf::Vec3 size = bar->IconSize(i);
        markers.push_back({960.0f + centre.x - size.x / 2, 540.0f - centre.y - size.y / 2, size.x,
                           size.y, i == bar->current() ? 0.9f : 0.3f});
    }
    return markers;
}

int Run(const Options& options, const std::filesystem::path& program_folder) {
    if (options.time) platform::SetLocalTime(*options.time);
    const platform::PathResolver resolver(options.firmware, program_folder);
    CheckFirmware(resolver);
    vsh::PrepareWave(resolver);
    platform::PathResolver::SetCurrent(&resolver);
    xsetting::Settings settings(*resolver.Writable("/dev_flash2/etc"));
    xsetting::Settings::SetCurrent(&settings);
    xuser::Users users(settings, *resolver.Writable("/dev_hdd0/home"));
    xuser::Users::SetCurrent(&users);
    np::Offline offline;
    np::Sample sample;
    np::Service& service = options.sample_friends ? static_cast<np::Service&>(sample) : offline;
    np::Service::SetCurrent(&service);
    const paf::LayoutTable layout = LoadLayout(resolver, "1080");
    paf::LayoutTable::SetCurrent(&layout);

    const auto font = paf::PhFont::Open(resolver);
    if (!font) throw std::runtime_error(font.error());
    paf::PhFont::SetCurrent(font->get());

    const auto window = platform::Window::Create("OpenVSH", {1920, 1080});
    gfx::Renderer renderer(*window);

    paf::SetTextureFactory(
        {.create = [](const gfx::Image& image) {
             return gfx::Renderer::Current()->CreateTexture(image.width, image.height,
                                                            image.levels, image.pixels);
         },
         .release = [](gfx::TextureId texture) {
             gfx::Renderer::Current()->ReleaseTexture(texture);
         }});

    paf::FrameClock clock;
    paf::FrameClock::SetCurrent(&clock);
    paf::KeyRepeat keys;
    using KeyAssign = paf::KeyRepeat::KeyAssign;
    keys.SetKeyAssign(settings.CrossDecides() ? KeyAssign::CrossDecides
                                              : KeyAssign::CircleDecides);
    paf::KeyRepeat::SetCurrent(&keys);

    // Outlives the views, which play through it, and ends before what it calls.
    paf::SoundOutput sound;
    paf::SoundOutput::SetCurrent(&sound);
    if (!settings.SoundEffect()) sound.Enable(false);  // 0xD3D70
    std::ofstream recording;
    if (!options.sound_file.empty()) recording.open(options.sound_file, std::ios::binary);
    const auto speakers = platform::AudioOutput::Create();
    sound.SetChannels(speakers->channels());
    speakers->Start([&](std::span<float> samples) {
        sound.Mix(samples);
        if (recording.is_open()) {
            recording.write(reinterpret_cast<const char*>(samples.data()),
                            static_cast<std::streamsize>(samples.size_bytes()));
        }
    });

    // Order matters: views use modules, and running jobs use both.
    paf::ModuleTable modules(resolver);
    paf::JobQueue jobs;
    // CELL_SYSUTIL_LANG_ENGLISH_US if it cannot be read, the default of the region.
    const auto language = settings.GetInt(xsetting::Id::Language).value_or(1);
    paf::ViewTable views(modules, resolver, jobs, static_cast<std::uint16_t>(language));
    vsh::Startup startup(views, jobs, options.boot_sequence);
    startup.Begin();

    paf::PhEditBox::SetPanelLoader(vsh::LoadKeyboard);
    float shown_ms = 0.0f;  // since the XMB appeared
    auto previous = std::chrono::steady_clock::now();
    for (int frame = 0; window->Pump() && (options.frames == 0 || frame < options.frames);
         ++frame) {
        const auto now = std::chrono::steady_clock::now();
        clock.Update(std::chrono::duration_cast<std::chrono::microseconds>(now - previous));
        previous = now;
        const float ms = clock.GetFrameTime() * 1000.0f;
        if (startup.phase() == vsh::Startup::Phase::XmbShown) shown_ms += ms;

        jobs.Dispatch();
        service.Update(ms);
        for (const paf::KeyEvent& event : keys.Update(
                 window->Buttons() | ScriptedButtons(options.keys, shown_ms), ms)) {
            paf::View::DispatchKey(event, clock);
        }
        for (const char16_t character : window->TakeText()) {
            if (paf::PhEditBox* const box = paf::PhEditBox::Editing()) box->OnCharacter(character);
        }
        window->SetTextInput(paf::PhEditBox::Editing() != nullptr);
        views.Update(clock);
        vsh::OptionMenu::Update(clock);
        const auto markers =
            options.show_layout ? LayoutMarkers() : std::vector<gfx::Marker>{};
        gfx::DrawList draws;
        const gfx::Area output = gfx::WideArea(window->size());
        renderer.SetScreenArea(output);
        paf::DrawContext context{draws, output.width, output.height,
                                 renderer.SpritePipeline(), renderer.SubtractPipeline(),
                                 renderer.SoftenPipeline()};
        if (const paf::CustomRender render = paf::GetCustomRender()) render(context);
        views.Draw(context);
        if (!renderer.Frame(markers, draws)) std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const auto program_folder = std::filesystem::absolute(argv[0]).parent_path();
        platform::StartReporting(program_folder / "vsh.log");
        Options options = ParseOptions(argc, argv, program_folder);
        if (!options.update.empty()) {
            vsh::InstallFirmware(options.update, program_folder);
            if (options.firmware.empty()) options.firmware = vsh::InstalledFirmware(program_folder);
        } else if (options.firmware.empty()) {
            const auto install = [&](const auto& update, const auto& progress) {
                vsh::InstallFirmware(update, program_folder, progress);
            };
            if (!platform::RunFirmwareSetup(install)) return 0;
            options.firmware = vsh::InstalledFirmware(program_folder);
        }
        return Run(options, program_folder);
    } catch (const std::exception& error) {
        paf::Log("{}", error.what());
        platform::ShowFatalError(error.what());
        return 1;
    }
}
