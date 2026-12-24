#include "paf/view.h"

#include "paf/job.h"
#include "paf/log.h"
#include "paf/xm_bar.h"
#include "platform/path_resolver.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace paf {
namespace {

ViewTable* g_views = nullptr;  // the firmware keeps this at 0x73191C

std::expected<Rco, std::string> LoadResource(const platform::PathResolver& resolver,
                                             std::string_view path) {
    const auto native = resolver.Resource(path);
    if (!native) return std::unexpected("not a firmware path");
    std::ifstream file(*native, std::ios::binary);
    if (!file) return std::unexpected("cannot open " + native->string());
    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), {}};
    return Rco::Parse({reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()});
}

}  // namespace

View::~View() {
    if (initialised_ && callbacks_.stop) callbacks_.stop(this);
}

void* View::GetInterface(int id) const {
    const auto found = interfaces_.find(id);
    return found == interfaces_.end() ? nullptr : found->second;
}

bool View::PageOpen(std::string_view name) {
    if (std::ranges::find(pages_, name, &OpenPage::name) != pages_.end()) return true;
    const Rco::Node* const page = resource_ ? resource_->Find(Rco::Page, name) : nullptr;
    if (!page) {
        Log("view {}: no page {}", name_, name);
        return false;
    }
    OpenPage open{std::string(name), {}};
    try {
        // vsh.elf: PafBuildRcoWidget 0x35F82C.
        for (const std::uint32_t child : page->children) {
            const Rco::Node& node = resource_->node(child);
            if (node.type == Rco::XMenu) {
                open.widgets.push_back(
                    std::make_unique<PhXmBar>(*resource_, node, LayoutTable::Current()));
            } else {
                Log("view {}: widget {} has unsupported type {:#x}", name_, node.name, node.type);
            }
        }
    } catch (const std::runtime_error& error) {
        Log("view {}: page {} is damaged: {}", name_, name, error.what());
        return false;
    }
    pages_.push_back(std::move(open));
    return true;
}

PhWidget* View::FindWidget(std::string_view name) const {
    for (const OpenPage& page : pages_) {
        for (const auto& widget : page.widgets) {
            if (widget->name() == name) return widget.get();
        }
    }
    return nullptr;
}

View* View::Find(std::string_view name) {
    if (!g_views) return nullptr;
    const auto found = std::ranges::find(g_views->views_, name, [](const auto& view) {
        return std::string_view(view->name());
    });
    return found == g_views->views_.end() ? nullptr : found->get();
}

ViewTable::ViewTable(ModuleTable& modules, const platform::PathResolver& resolver, JobQueue& jobs)
    : modules_(modules), resolver_(resolver), jobs_(jobs) {
    g_views = this;
}

ViewTable::~ViewTable() {
    // Views stop in reverse load order and can still find earlier ones.
    while (!views_.empty()) {
        const std::unique_ptr<View> view = std::move(views_.back());
        views_.pop_back();
    }
    g_views = nullptr;
}

// Worker thread.
std::unique_ptr<View> ViewTable::Create(const ViewParam& param) const {
    std::unique_ptr<View> view(new View);
    view->name_ = param.name;
    if (!param.module.empty()) {
        view->module_ = modules_.Load(param.module);
        if (!view->module_) return nullptr;
        const auto* callbacks =
            static_cast<const ViewCallbacks*>(view->module_->GetInterface(param.callbacks_interface));
        if (!callbacks) {
            Log("view {}: {} has no interface {}", param.name, param.module,
                param.callbacks_interface);
            return nullptr;
        }
        view->callbacks_ = *callbacks;
    }
    if (!param.resource.empty()) {
        auto resource = LoadResource(resolver_, param.resource);
        if (!resource) {
            Log("view {}: resource {} failed: {}", param.name, param.resource, resource.error());
            return nullptr;
        }
        view->resource_ = std::move(*resource);
    }
    if (view->callbacks_.init) view->callbacks_.init(view.get());
    view->initialised_ = true;
    return view;
}

void ViewTable::Load(ViewParam param, std::function<void(View&)> loaded) {
    auto created = std::make_shared<std::unique_ptr<View>>();
    jobs_.Start([this, created, param = std::move(param)] { *created = Create(param); },
                [this, created, loaded = std::move(loaded)] {
                    if (!*created) return;
                    View& view = *views_.emplace_back(std::move(*created));
                    if (view.callbacks_.start) view.callbacks_.start(&view);
                    if (loaded) loaded(view);
                });
}

void ViewTable::Update(const FrameClock& clock) {
    for (const auto& view : views_) {
        for (const auto& page : view->pages_) {
            for (const auto& widget : page.widgets) widget->Update(clock);
        }
    }
}

void ViewTable::Unload(std::string_view name) {
    const auto found = std::ranges::find(
        views_, name, [](const auto& view) { return std::string_view(view->name()); });
    if (found == views_.end()) return;
    const std::unique_ptr<View> view = std::move(*found);
    views_.erase(found);
}

}  // namespace paf
