#include "vsh/option_menu.h"

#include "basic_plugins/interface.h"
#include "paf/custom_render.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/menu_list.h"
#include "paf/widget.h"

#include <map>
#include <optional>
#include <string>

namespace vsh {
namespace {

constexpr std::uint32_t kLineWidth = 0x4BC, kLineHeight = 0x4BD;
constexpr std::uint32_t kBackWidth = 0x4BE, kBackHeight = 0x4BF;
constexpr std::uint32_t kEdge = 0x4B6;  // of the panel, before its x
constexpr std::uint32_t kY = 0x4B8, kHiddenZ = 0x4B9;
constexpr std::uint32_t kPitch = 0x4B7, kTextSize = 0x14;
constexpr std::uint32_t kListX = 0x367, kListY = 0x368;  // 0xCEDD8 in sysconf_plugin

constexpr float kPollMs = 33.3f;    // 0x68CE0C
constexpr float kMoveMs = 300.0f;   // 0x68CDE0
constexpr float kCloseMs = 310.0f;  // 0x68CE10

enum class State { Waiting, Open, Closing };
struct Panel {
    std::string view, page;
    State state = State::Waiting;
    float wait_ms = kPollMs;
};
std::optional<Panel> g_panel;

// The panel's plane, or null if its view is gone.
paf::PhPlane* Root(const Panel& panel) {
    const paf::View* const view = paf::View::Find(panel.view);
    return view ? dynamic_cast<paf::PhPlane*>(view->PageRoot(panel.page)) : nullptr;
}

// Images of system_plugin, made once since textures are never freed.
std::optional<gfx::TextureId> SystemTexture(const char* name) {
    static std::map<std::string, gfx::TextureId> textures;
    if (const auto found = textures.find(name); found != textures.end()) return found->second;
    const paf::View* const system = paf::View::Find("system_plugin");
    if (!system) return {};
    const auto image = system->GetTexture(name);
    if (!image) {
        paf::Log("option menu: {}", image.error());
        return {};
    }
    const auto texture = paf::CreateTexture(*image);
    if (texture) textures.emplace(name, *texture);
    return texture;
}

paf::PhPlane* Child(paf::PhWidget& root, const char* suffix) {
    return dynamic_cast<paf::PhPlane*>(root.Find(root.name() + suffix));
}

void SetLook(paf::PhPlane* plane, const char* texture, std::uint32_t width, std::uint32_t height) {
    if (!plane) return;
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    if (const auto image = SystemTexture(texture)) plane->SetTexture(*image);
    plane->SetSize({table.Grid(width), table.Grid(height), 0.0f});
}

}  // namespace

bool OptionMenu::IsAlive() { return g_panel.has_value(); }

bool OptionMenu::Open(paf::View& view, std::string_view page, std::uint32_t x) {
    if (g_panel || !view.PageOpen(page)) return false;
    auto* const root = dynamic_cast<paf::PhPlane*>(view.PageRoot(page));
    if (!root) {
        paf::Log("option menu: page {} has no plane", page);
        view.PageClose(page);
        return false;
    }
    g_panel = Panel{view.name(), std::string(page)};

    // 0x348B88. The root also gets tex_optionmenu_base, a black image that is
    // subtracted, so it never changes the picture.
    SetLook(Child(*root, "_BG0"), "tex_optionmenu_line", kLineWidth, kLineHeight);
    SetLook(Child(*root, "_BG1"), "tex_optionmenu_bg", kBackWidth, kBackHeight);
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    if (auto* const list =
            dynamic_cast<paf::PhMenuList*>(root->Find(root->name() + "_LowerMenu"))) {
        list->SetPitch(table.Grid(kPitch));
        list->SetTextSize(table.Grid(kTextSize));
        list->SetPosition({table.Grid(kListX), table.Grid(kListY), 0.0f});
    }
    root->SetPosition({table.Grid(x) - table.Grid(kEdge), table.Grid(kY), 0.0f});
    root->offset.Set({0.0f, 0.0f, table.Grid(kHiddenZ)});
    root->alpha.Set(0.0f);
    return true;
}

void OptionMenu::Close(paf::View& view, std::string_view page, std::string_view next) {
    if (!g_panel || g_panel->state == State::Closing || g_panel->view != view.name() ||
        g_panel->page != page) {
        return;
    }
    view.PageActivate(next);
    g_panel->state = State::Closing;
    g_panel->wait_ms = kCloseMs;
    // 0x348010.
    if (paf::PhPlane* const root = Root(*g_panel)) {
        const paf::FrameClock& clock = paf::FrameClock::Current();
        const float z = paf::LayoutTable::Current().Grid(kHiddenZ);
        root->offset.MoveTo({0.0f, 0.0f, z}, kMoveMs, clock, paf::Curve::DampSlow);
        root->alpha.MoveTo(0.0f, kMoveMs, clock, paf::Curve::DampSlow);
    }
}

void OptionMenu::Update(const paf::FrameClock& clock) {
    if (!g_panel) return;
    paf::PhPlane* const root = Root(*g_panel);
    if (!root) return g_panel.reset();
    // 0x346D84 follows the colour over a second; it changes too slowly to tell.
    if (paf::PhPlane* const back = Child(*root, "_BG1")) {
        if (const auto* const system = basic_plugins::System()) back->SetColour(system->colour());
    }
    if (g_panel->state == State::Open) return;
    g_panel->wait_ms -= clock.GetFrameTime() * 1000.0f;
    if (g_panel->wait_ms > 0.0f) return;
    if (g_panel->state == State::Waiting) {
        // 0x3483F8 waits for the images here, which ours never need.
        g_panel->state = State::Open;
        root->offset.MoveTo({}, kMoveMs, clock);
        root->alpha.MoveTo(1.0f, kMoveMs, clock, paf::Curve::Sine);
        basic_plugins::PlaySound("snd_option");
        return;
    }
    const Panel closed = *std::exchange(g_panel, std::nullopt);
    if (paf::View* const view = paf::View::Find(closed.view)) view->PageClose(closed.page);
}

}  // namespace vsh
