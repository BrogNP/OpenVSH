// category_setting_plugin.sprx: the Settings category.
#include "basic_plugins/interface.h"
#include "category_setting_plugin/interface.h"
#include "category_setting_plugin/setting_list.h"
#include "custom_render_plugin/interface.h"
#include "paf/custom_render.h"
#include "paf/export.h"
#include "paf/layout_table.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/timer.h"
#include "paf/view.h"
#include "sysconf_plugin/interface.h"
#include "xmb_plugin/interface.h"

#include <algorithm>
#include <map>
#include <vector>

namespace {

using namespace category_setting;
using Text = paf::PhXmItem::Text;

// 0x6148.
constexpr std::uint32_t kIconWidth = 0x364;
constexpr std::uint32_t kIconHeight = 0x365;
constexpr std::uint32_t kTextX = 0x12E;

// The console reads this from its hardware. Ours has none, so this is the US
// retail id, to go with the US English that vsh starts in.
constexpr int kTargetId = 0x84;

paf::View* g_view = nullptr;
paf::PhXmList* g_list = nullptr;  // 0x942C
std::vector<const Setting*> g_rows;

void SetText(paf::PhXmItem& item, Text which, const char* name) {
    if (const auto text = g_view->GetString(name)) {
        item.SetText(which, *text);
    } else {
        paf::Log("category_setting_plugin: {}", text.error());
    }
}

// 0x6148.
void CreateItem(paf::PhXmItem& item, int index) {
    const Setting& row = *g_rows[index];
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    SetText(item, Text::Title, row.title);
    SetText(item, Text::Description, row.description);
    item.SetTextX(table.Grid(kTextX));
    item.SetIconSize({table.Grid(kIconWidth), table.Grid(kIconHeight), 0.0f});
    item.SetUnfocusedAlpha(Text::Description, 0.0f);
    if (!row.icon) {
        static const auto texture = [] {
            const auto image = g_view->GetTexture("tex_edy");
            return image ? paf::CreateTexture(*image) : std::optional<gfx::TextureId>();
        }();
        if (texture) item.SetIcon(*texture);
    } else if (!custom_render::SetItemIcon(item, row.icon)) {
        paf::Log("category_setting_plugin: no icon for {}", row.title);
    }
}

// A chosen row that has nothing to open gets its glow back.
void CancelPush() {
    if (g_list) g_list->FocusIn(paf::FrameClock::Current());
}

// 0x4100. Only sysconf_plugin exists so far.
void OpenSubmenu(const Setting& row) {
    const paf::View* const view = paf::View::Find("sysconf_plugin");
    const auto* const sysconf =
        view && row.plugin == xmb::kSysconf
            ? static_cast<const sysconf::Interface*>(view->GetInterface(sysconf::kInterface))
            : nullptr;
    if (!sysconf || !sysconf->open(row.argument)) CancelPush();
}

// 0x56A4.
void OnPush(bool repeat) {
    const auto* const modules = xmb::Get<xmb::ModuleInterface>(xmb::kModuleInterface);
    if (repeat || !modules) return;
    const Setting& row = *g_rows[g_list->current()];
    g_list->FocusOut();
    basic_plugins::PlaySound("snd_category_decide");
    if (modules->is_loaded(row.plugin)) return OpenSubmenu(row);
    modules->load(
        row.plugin,
        [](bool ok, const void* argument) {
            if (ok) {
                OpenSubmenu(*static_cast<const Setting*>(argument));
            } else {
                CancelPush();
            }
        },
        &row);
}

// 0x6908. The numbers are at 0x86C4 to 0x86D8.
void OnState(float ms, unsigned state, unsigned) {
    if (!g_list) return;
    const paf::FrameClock& clock = paf::FrameClock::Current();
    const unsigned depth = state & xmb::kDepth;
    if (depth == 0) {
        g_list->SetFocusItemAlpha(1.0f, ms, clock);
        g_list->SetOtherItemAlpha(1.0f, ms, clock);
        g_list->SetLabelAlpha(1.0f, ms, clock);
        g_list->UpdateForm(ms, clock);
        g_list->FocusIn(clock);
        return;
    }
    const auto d = static_cast<float>(depth);
    const float step = paf::LayoutTable::Current().Factor(22);
    g_list->SetFocusItemAlpha(0.8f - 0.1f * d, ms, clock);
    g_list->SetOtherItemAlpha(0.25f / d, ms, clock);
    g_list->MoveOtherItems(step * -0.47f * d, step * 0.6f * d, ms, clock);
}

void ReleaseLabels() { if (g_list) g_list->ShowLabels(false); }
void RestoreLabels() { if (g_list) g_list->ShowLabels(true); }

std::map<int, int> g_last_rows;
RowInterface g_row_interface{
    .set = [](int submenu, int row) { g_last_rows[submenu] = row; },
    .get = [](int submenu) { return g_last_rows[submenu]; },
};

// 0x6D08.
void Create(paf::PhXmList& list, int index) {
    g_list = &list;
    g_rows = RetailSettings(kTargetId, false);
    list.SetItemType(1);
    list.on_create_item = CreateItem;
    list.on_push = OnPush;
    list.SetItemNum(static_cast<int>(g_rows.size()), std::max(index, 0),
                    paf::FrameClock::Current());
}

Interface g_interface{.create = Create,
                      .on_state = OnState,
                      .release_labels = ReleaseLabels,
                      .restore_labels = RestoreLabels};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        view->SetInterface(kInterface, &g_interface);
        view->SetInterface(kRowInterface, &g_row_interface);
    },
    .start = nullptr,
    .unknown2 = nullptr,
    // 0x4834. The list belongs to xmb_plugin, which outlives this view.
    .stop = [](paf::View*) {
        if (g_list) {
            g_list->SetItemNum(0, 0, paf::FrameClock::Current());
            g_list->on_create_item = nullptr;
            g_list->on_push = nullptr;
        }
        g_list = nullptr;
        g_view = nullptr;
    },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
