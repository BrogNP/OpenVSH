// explore_plugin.sprx: fills every category except Settings with rows. Choosing
// one does nothing yet.
#include "basic_plugins/interface.h"
#include "custom_render_plugin/interface.h"
#include "explore_plugin/category.h"
#include "explore_plugin/interface.h"
#include "explore_plugin/rows.h"
#include "paf/export.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/timer.h"
#include "paf/view.h"
#include "platform/path_resolver.h"
#include "xmbml/xmbml.h"

#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr float kInsertMs = 200.0f;  // 0x270994 and 0x270998

paf::View* g_view = nullptr;

// What fills each category on a retail console. 0x27A4AC, mode 1. Settings has
// its own plugin.
struct Category {
    std::string_view list;
    std::string_view url;
};
constexpr Category kCategories[] = {
    {"list_user", "category_user.xml#root"},
    {"list_photo", "category_photo.xml#root"},
    {"list_music", "category_music.xml#root"},
    {"list_video", "category_video.xml#root"},
    {"list_tv", "category_tv.xml#root"},
    {"list_game", "category_game.xml#root"},
    {"list_network", "category_network.xml#root"},
    {"list_psn", "category_psn.xml#root"},
    {"list_friend", "category_friend.xml#root"},
};

// The files read so far. Some categories share views, so they are kept until
// all have loaded.
class Files {
public:
    const xmbml::Document* Load(std::string_view name) {
        const auto [entry, is_new] = files_.try_emplace(std::string(name));
        if (!is_new) return entry->second ? &*entry->second : nullptr;
        const auto file = platform::PathResolver::Current()->Read(
            "/dev_flash/vsh/resource/explore/xmb/" + entry->first);
        auto document = file ? xmbml::Document::Parse(*file)
                             : std::expected<xmbml::Document, std::string>(
                                   std::unexpected(file.error()));
        if (!document) {
            paf::Log("explore_plugin: {}: {}", name, document.error());
            return nullptr;
        }
        entry->second = std::move(*document);
        return &*entry->second;
    }

private:
    std::map<std::string, std::optional<xmbml::Document>> files_;
};

// One category's rows. The class behind the firmware's has vtable 0x27B780.
class TopView {
public:
    explicit TopView(paf::PhXmList& list) : list_(list) {
        list_.SetItemType(1);
        list_.on_create_item = [this](paf::PhXmItem& item, int index) {
            explore::BuildRow(item, rows_[index], *g_view);
        };
        // 0x5C908.
        list_.on_focus_change = [](int now, int before) {
            using enum custom_render::Particles::Direction;
            custom_render::MenuStep(now < before ? Up : Down);
        };
        // 0x57BB0.
        default_on_scroll_ = std::exchange(
            list_.on_scroll, [] { basic_plugins::PlaySound("snd_cursor"); });
        list_.SetItemNum(0, 0, paf::FrameClock::Current());
    }
    // The list belongs to xmb_plugin, which outlives this view.
    ~TopView() {
        list_.SetItemNum(0, 0, paf::FrameClock::Current());
        list_.on_create_item = nullptr;
        list_.on_focus_change = nullptr;
        list_.on_scroll = std::move(default_on_scroll_);
    }
    TopView(const TopView&) = delete;
    TopView& operator=(const TopView&) = delete;

    // The first row added keeps the focus while others appear around it, so
    // the order matters. 0x485A4 and 0x6D900.
    void Fill(const std::vector<explore::Segment>& segments) {
        std::vector<int> added(segments.size());
        for (const std::size_t i : explore::LoadOrder(segments)) {
            int index = 0;
            for (std::size_t before = 0; before < i; ++before) index += added[before];
            for (const explore::Row& row : segments[i].rows) {
                rows_.insert(rows_.begin() + index, row);
                list_.InsertItem(index++, kInsertMs, paf::FrameClock::Current());
                ++added[i];
            }
        }
    }

private:
    paf::PhXmList& list_;
    std::vector<explore::Row> rows_;
    std::function<void()> default_on_scroll_;
};

std::vector<std::unique_ptr<TopView>> g_views;

void LoadCategory(paf::PhXmBar& bar, int index, Files& files) {
    const auto category = std::ranges::find(kCategories, bar.list_name(index), &Category::list);
    if (category == std::end(kCategories)) return;
    const auto load = [&](std::string_view name) { return files.Load(name); };
    g_views.push_back(std::make_unique<TopView>(bar.items(index)));
    g_views.back()->Fill(explore::ReadCategory(category->url, load, explore::Console{}));
}

void Load(paf::PhXmBar& bar) {
    Files files;
    g_views.clear();
    LoadCategory(bar, bar.current(), files);
    for (int i = bar.count(); i-- > 0;) {
        if (i != bar.current()) LoadCategory(bar, i, files);
    }
}

explore::Interface g_interface{.load = Load};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) {
        g_view = view;
        view->SetInterface(explore::kInterface, &g_interface);
    },
    .start = nullptr,
    .unknown2 = nullptr,
    .stop = [](paf::View*) {
        g_views.clear();
        g_view = nullptr;
    },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
