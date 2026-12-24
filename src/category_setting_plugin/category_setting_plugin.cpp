// category_setting_plugin.sprx: the Settings category. Only its rows exist so
// far; choosing one does nothing.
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

#include <algorithm>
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

// 0x6D08.
void Create(paf::PhXmList& list, int index) {
    g_list = &list;
    g_rows = RetailSettings(kTargetId, false);
    list.SetItemType(1);
    list.on_create_item = CreateItem;
    list.SetItemNum(static_cast<int>(g_rows.size()), std::max(index, 0),
                    paf::FrameClock::Current());
}

Interface g_interface{.create = Create};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        view->SetInterface(kInterface, &g_interface);
    },
    .start = nullptr,
    .unknown2 = nullptr,
    // 0x4834. The list belongs to xmb_plugin, which outlives this view.
    .stop = [](paf::View*) {
        if (g_list) {
            g_list->SetItemNum(0, 0, paf::FrameClock::Current());
            g_list->on_create_item = nullptr;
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
