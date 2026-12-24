// custom_render_plugin.sprx: icons, the wave and boot effects. Only the icons
// exist so far.
#include "custom_render_plugin/icon_renderer.h"
#include "custom_render_plugin/interface.h"
#include "paf/custom_render.h"
#include "paf/log.h"
#include "paf/view.h"

#include <memory>
#include <optional>
#include <stdexcept>

namespace {

using namespace custom_render;

std::optional<IconAssets> g_assets;  // between init and start
std::unique_ptr<IconRenderer> g_icons;

// The object the firmware stores on a list (vtable 0x9CF60).
class IconDraw : public paf::CustomDraw {
public:
    explicit IconDraw(int number) : number_(number) {}
    void Draw(paf::DrawContext& context, const paf::Vec3& centre, const paf::Vec3& size,
              float alpha) override {
        if (g_icons) g_icons->Draw(context, number_, centre, size, alpha);
    }

private:
    int number_;
};

bool SetIcon(paf::PhXmBar& bar, int list, int number) {
    if (!g_icons || !g_icons->HasIcon(number)) return false;
    bar.SetIcon(list, std::make_unique<IconDraw>(number));
    return true;
}

Interface g_interface{.set_icon = SetIcon};

void Init(paf::View* view) {
    auto assets = IconAssets::Load();
    if (assets) {
        g_assets = std::move(*assets);
    } else {
        paf::Log("custom_render_plugin: no icons: {}", assets.error());
    }
    view->SetInterface(kInterface, &g_interface);
}

void Start(paf::View*) {
    gfx::Renderer* const renderer = gfx::Renderer::Current();
    if (!renderer || !g_assets) return;
    try {
        g_icons = std::make_unique<IconRenderer>(*renderer, std::move(*g_assets));
    } catch (const std::runtime_error& error) {
        paf::Log("custom_render_plugin: no icons: {}", error.what());
        return;
    }
    g_assets.reset();
    paf::SetCustomRender([](paf::DrawContext&) { g_icons->BeginFrame(); });
}

void Stop(paf::View*) {
    paf::SetCustomRender(nullptr);
    g_icons.reset();
    g_assets.reset();
}

paf::ViewCallbacks g_callbacks{
    .init = Init, .start = Start, .unknown2 = nullptr, .stop = Stop};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
