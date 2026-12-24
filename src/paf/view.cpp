#include "paf/view.h"

#include "paf/gim.h"
#include "paf/job.h"
#include "paf/log.h"
#include "paf/sound.h"
#include "paf/xm_bar.h"
#include "platform/path_resolver.h"

#include <algorithm>
#include <bit>
#include <stdexcept>

namespace paf {
namespace {

ViewTable* g_views = nullptr;  // the firmware keeps this at 0x73191C

struct SoundName {
    std::string view, name;
};
std::map<DefaultSound, SoundName> g_default_sounds;

std::expected<Rco, std::string> LoadResource(const platform::PathResolver& resolver,
                                             std::string_view path) {
    const auto bytes = resolver.Read(path);
    if (!bytes) return std::unexpected(bytes.error());
    return Rco::Parse(*bytes);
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
                auto bar = std::make_unique<PhXmBar>(*resource_, node, LayoutTable::Current());
                bar->on_scroll = [] { PlayDefaultSound(DefaultSound::CategoryMove); };
                open.widgets.push_back(std::move(bar));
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

std::expected<gfx::Image, std::string> View::GetTexture(std::string_view name) const {
    const Rco::Node* const node = resource_ ? resource_->Find(Rco::Texture, name) : nullptr;
    if (!node) return std::unexpected(std::format("{} has no texture {}", name_, name));
    const auto file = resource_->TextureData(*node);
    if (!file) return std::unexpected(file.error());
    return ReadGim(*file);
}

void View::PlaySound(std::string_view name, float volume) {
    SoundOutput* const output = SoundOutput::Current();
    if (!output) return;
    auto found = sounds_.find(name);
    if (found == sounds_.end()) {
        std::shared_ptr<const SoundClip> clip;  // stays null if damaged, so logged once
        const Rco::Node* const node = resource_ ? resource_->Find(Rco::Sound, name) : nullptr;
        if (auto channels = node ? resource_->SoundData(*node) : std::unexpected("not found")) {
            clip = std::make_shared<SoundClip>(std::move(*channels));
        } else {
            Log("view {}: sound {}: {}", name_, name, channels.error());
        }
        found = sounds_.emplace(name, std::move(clip)).first;
    }
    output->Play(found->second, volume);
}

void View::SetDefaultSound(DefaultSound which, std::string view, std::string name) {
    g_default_sounds[which] = {std::move(view), std::move(name)};
}

void View::PlayDefaultSound(DefaultSound which) {
    const auto found = g_default_sounds.find(which);
    if (found == g_default_sounds.end()) return;
    if (View* const view = Find(found->second.view)) view->PlaySound(found->second.name);
}

void View::PageClose(std::string_view name) {
    std::erase_if(pages_, [&](const OpenPage& page) { return page.name == name; });
}

bool View::PlayAnimation(std::string_view name) {
    const Rco::Node* const node = resource_ ? resource_->Find(Rco::Animation, name) : nullptr;
    if (!node) {
        Log("view {}: no animation {}", name_, name);
        return false;
    }
    playing_.push_back({node, 0, 0.0f});
    return true;
}

void View::Notify(int message) {
    if (const auto listener = listener_) listener(message);
}

void View::Advance(float ms) {
    // An event may start another animation, which then waits for the next frame.
    const std::size_t count = playing_.size();
    for (std::size_t i = 0; i < count; ++i) {
        playing_[i].wait_ms -= ms;
        while (playing_[i].wait_ms <= 0.0f &&
               playing_[i].step < playing_[i].animation->children.size()) {
            const Rco::Node& step =
                resource_->node(playing_[i].animation->children[playing_[i].step++]);
            if (step.type == Rco::AnimationDelay && step.data.size() >= 4) {
                playing_[i].wait_ms += std::bit_cast<float>(step.U32(0));
            } else if (step.type == Rco::AnimationEvent) {
                constexpr std::string_view kNative = "native:/";
                const std::string name = resource_->EventName(step);
                const auto found = std::ranges::find_if(events_, [&](const ViewEvent& event) {
                    return name.starts_with(kNative) && name.substr(kNative.size()) == event.name;
                });
                if (found != events_.end()) {
                    found->call(this);
                } else {
                    Log("view {}: nothing handles event {}", name_, name);
                }
            }
        }
    }
    std::erase_if(playing_, [](const Playing& playing) {
        return playing.wait_ms <= 0.0f && playing.step >= playing.animation->children.size();
    });
}

// vsh.elf: 0x35EAC0.
std::expected<std::u16string, std::string> View::GetString(std::string_view name) const {
    if (!resource_) return std::unexpected(std::format("{} has no resource", name_));
    auto text = resource_->Text(language_, name);
    if (!text) return std::unexpected(std::format("{}: {}", name_, text.error()));
    return text;
}

void View::Load(ViewParam param, void (*loaded)(View&)) {
    if (g_views) g_views->Load(std::move(param), loaded);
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

ViewTable::ViewTable(ModuleTable& modules, const platform::PathResolver& resolver, JobQueue& jobs,
                     std::uint16_t language)
    : modules_(modules), resolver_(resolver), jobs_(jobs), language_(language) {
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
    view->language_ = language_;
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
        view->Advance(clock.GetFrameTime() * 1000.0f);
        for (const auto& page : view->pages_) {
            for (const auto& widget : page.widgets) widget->Update(clock);
        }
    }
}

void ViewTable::Draw(DrawContext& context) const {
    for (const auto& view : views_) {
        for (const auto& page : view->pages_) {
            for (const auto& widget : page.widgets) widget->Draw(context);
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
