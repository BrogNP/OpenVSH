// custom_render_plugin.sprx: icons, the wave and boot effects.
#include "basic_plugins/interface.h"
#include "custom_render_plugin/icon_renderer.h"
#include "custom_render_plugin/interface.h"
#include "paf/custom_render.h"
#include "custom_render_plugin/scene_renderer.h"
#include "custom_render_plugin/system_colour.h"
#include "paf/log.h"
#include "paf/sound.h"
#include "paf_ext/interface.h"
#include "paf/timer.h"
#include "paf/view.h"
#include "platform/local_time.h"
#include "platform/path_resolver.h"
#include "raf/interface.h"

#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

namespace {

using namespace custom_render;

std::optional<IconAssets> g_assets;  // between init and start
std::unique_ptr<IconRenderer> g_icons;
std::optional<SceneAssets> g_scene_assets;  // the same
std::unique_ptr<SceneRenderer> g_scene;

// The object the firmware stores on a list or row (vtable 0x9CF60).
class IconDraw : public paf::CustomDraw {
public:
    explicit IconDraw(int number) : number_(number) {}
    void Draw(paf::DrawContext& context, const paf::Vec3& centre, const paf::Vec3& size,
              float alpha) override {
        if (!g_icons) return;
        g_icons->Draw(context, number_, centre, size, alpha);
        // A moving icon blows the sparkles about. 0x2F90C.
        if (Particles* const particles = g_scene ? g_scene->particles() : nullptr) {
            particles->IconAt(g_scene->scene().settings(), this, centre.x / 960.0f,
                              centre.y / 540.0f,
                              static_cast<float>(context.width) /
                                  static_cast<float>(context.height));
        }
    }

private:
    int number_;
};

bool SetIcon(paf::PhXmBar& bar, int list, int number) {
    if (!g_icons || !g_icons->HasIcon(number)) return false;
    bar.SetIcon(list, std::make_unique<IconDraw>(number));
    return true;
}

bool SetIconOfItem(paf::PhXmItem& item, int number) {
    if (!g_icons || !g_icons->HasIcon(number)) return false;
    item.SetIcon(std::make_unique<IconDraw>(number));
    return true;
}

void MenuStep(Particles::Direction direction) {
    if (Particles* const particles = g_scene ? g_scene->particles() : nullptr) {
        particles->MenuStep(direction);
    }
}

// 0x1AFDC. Full brightness is the setting at 0xA03BC, 1 unless a theme darkens it.
void FadeBackground(float ms, bool show) {
    if (g_scene) g_scene->scene().Fade(show ? 1.0f : 0.0f, ms / 1000.0f);
}

// 0x15B54.
void SetColour(int colour) {
    if (g_scene) g_scene->scene().SetColour(colour, platform::LocalTime());
}

// While it exists, the menu makes no sound.
class QuietMenu {
public:
    QuietMenu() { Enable(false); }
    ~QuietMenu() { Enable(true); }
    QuietMenu(const QuietMenu&) = delete;
    QuietMenu& operator=(const QuietMenu&) = delete;

private:
    static void Enable(bool enable) {
        if (paf::SoundOutput* const output = paf::SoundOutput::Current()) output->Enable(enable);
    }
};

// The boot logo and its sound, held from the start of the sequence to its end.
struct BootLogo {
    std::shared_ptr<paf::Module> raf;
    std::vector<std::uint8_t> file;
    std::unique_ptr<raf::Playback> playback;  // after `raf`, so that it goes first
    bool started = false;

    QuietMenu quiet;
    std::shared_ptr<paf::Module> paf_ext;
    std::unique_ptr<paf_ext::Micon> sound;  // after `paf_ext`, for the same reason
};
std::optional<BootLogo> g_boot_logo;

// 0x180C8.
void LoadBootLogo() {
    g_boot_logo.emplace();
    g_boot_logo->raf = paf::Module::Load("/dev_flash/vsh/module/raf.sprx");
    const platform::PathResolver* const resolver = platform::PathResolver::Current();
    if (!g_boot_logo->raf || !resolver) return;
    auto file = resolver->Read("/dev_flash/vsh/resource/coldboot.raf");
    if (file) {
        g_boot_logo->file = std::move(*file);
    } else {
        paf::Log("custom_render_plugin: no boot logo: {}", file.error());
    }
}

// 0x18068, after everything else in the background.
void DrawBootLogo(paf::DrawContext& context, float seconds) {
    if (!g_boot_logo || g_boot_logo->file.empty()) return;
    BootLogo& logo = *g_boot_logo;
    if (!std::exchange(logo.started, true)) {
        const auto* const player =
            static_cast<const raf::Interface*>(logo.raf->GetInterface(raf::kInterface));
        if (player) logo.playback = player->play(logo.file, context);
    }
    if (logo.playback) logo.playback->Draw(context, seconds);
}

// The events of anim_coldboot2, from the table at 0x9CBC0.
constexpr paf::ViewEvent kEvents[] = {
    {"anim_coldboot_BootBG2",  // 0x110DC
     [](paf::View*, const paf::EventArgs&) {
         if (g_scene) g_scene->scene().StartColdBoot(platform::LocalTime());
     }},
    {"anim_coldboot_NormalBG2",  // 0x11B20
     [](paf::View*, const paf::EventArgs&) {
         if (g_scene) g_scene->scene().EndColdBoot(platform::LocalTime());
     }},
    {"anim_coldboot_ShowGUI",  // 0x4110
     [](paf::View* view, const paf::EventArgs&) {
         if (g_scene) g_scene->scene().FollowClockAgain();
         view->Notify(0);
     }},
    {"anim_coldboot_Finished",  // 0x3C10
     [](paf::View* view, const paf::EventArgs&) {
         view->PageClose("page_coldboot");
         g_boot_logo.reset();
     }},
};

// 0x15E1C.
void PlayBootSound() {
    const paf::SoundOutput* const output = paf::SoundOutput::Current();
    if (!output) return;
    g_boot_logo->paf_ext = paf::Module::Load("/dev_flash/vsh/module/paf_ext.sprx");
    if (!g_boot_logo->paf_ext) return;
    const auto* const player = static_cast<const paf_ext::Interface*>(
        g_boot_logo->paf_ext->GetInterface(paf_ext::kInterface));
    if (!player) return;
    // 0x38F4 asks for 6 or 8 speakers.
    g_boot_logo->sound = player->play(output->channels() >= 6
                                          ? "/dev_flash/vsh/resource/coldboot_multi.ac3"
                                          : "/dev_flash/vsh/resource/coldboot_stereo.ac3");
}

// 0x15DC4.
bool StartColdBoot() {
    paf::View* const view = paf::View::Find("custom_render_plugin");
    if (!view || !view->PageOpen("page_coldboot", 10) || !view->PlayAnimation("anim_coldboot2")) {
        return false;
    }
    LoadBootLogo();
    PlayBootSound();
    return true;
}

Interface g_interface{.set_icon = SetIcon,
                      .set_item_icon = SetIconOfItem,
                      .menu_step = MenuStep,
                      .fade_background = FadeBackground,
                      .set_colour = SetColour,
                      .start_cold_boot = StartColdBoot};

void Render(paf::DrawContext& context) {
    const float seconds = paf::FrameClock::Current().GetFrameTime();
    const std::tm now = platform::LocalTime();
    if (g_scene) {
        g_scene->Draw(context, seconds, now);
        const Moment& moment = g_scene->scene().moment();
        if (const auto* const system = basic_plugins::System()) {
            system->set_colour(SystemColourAt(moment.day_fraction, moment.month, moment.day));
        }
    }
    DrawBootLogo(context, seconds);
    if (g_icons && g_scene) g_icons->BeginFrame(g_scene->scene(), seconds);
}

void Init(paf::View* view) {
    auto assets = IconAssets::Load();
    if (assets) {
        g_assets = std::move(*assets);
    } else {
        paf::Log("custom_render_plugin: no icons: {}", assets.error());
    }
    auto scene = SceneAssets::Load();
    if (scene) {
        g_scene_assets = std::move(*scene);
    } else {
        paf::Log("custom_render_plugin: no background: {}", scene.error());
    }
    view->SetInterface(kInterface, &g_interface);
    view->SetEvents(kEvents);
}

void Start(paf::View*) {
    gfx::Renderer* const renderer = gfx::Renderer::Current();
    if (!renderer) return;
    try {
        if (g_scene_assets) {
            g_scene = std::make_unique<SceneRenderer>(*renderer, std::move(*g_scene_assets));
        }
        if (g_assets) g_icons = std::make_unique<IconRenderer>(*renderer, std::move(*g_assets));
    } catch (const std::runtime_error& error) {
        paf::Log("custom_render_plugin: {}", error.what());
    }
    g_scene_assets.reset();
    g_assets.reset();
    paf::SetCustomRender(Render);
}

void Stop(paf::View*) {
    paf::SetCustomRender(nullptr);
    g_boot_logo.reset();
    g_icons.reset();
    g_scene.reset();
    g_assets.reset();
    g_scene_assets.reset();
}

paf::ViewCallbacks g_callbacks{
    .init = Init, .start = Start, .unknown2 = nullptr, .stop = Stop};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
