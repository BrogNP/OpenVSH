#include "paf/view.h"

#include "paf/gim.h"
#include "paf/job.h"
#include "paf/log.h"
#include "paf/menu_list.h"
#include "paf/sound.h"
#include "paf/text.h"
#include "paf/xm_bar.h"
#include "paf/xm_list.h"
#include "platform/path_resolver.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace paf {
namespace {

// Where nodes store the events they raise. vsh.elf: 0x35F82C and 0x35F280.
namespace page_event {
constexpr std::size_t Init = 0x04, Cancel = 0x0C, Activate = 0x1C;
}
namespace list_event {
constexpr std::size_t Init = 0x38, CursorMove = 0x5C, ScrollIn = 0x64, Push = 0x74;
}
namespace menu_event {
constexpr std::size_t Init = 0x38, Push = 0x80, CursorMove = 0x88;
}

// Where planes store their image, as texts store their words, and how it is cut.
namespace plane_data {
constexpr std::size_t Texture = 0x58, Mode = 0x60;
}

unsigned g_opened = 0;  // pages so far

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
    for (const auto& [name, texture] : textures_) {
        if (texture) ReleaseTexture(texture->id);
    }
}

void* View::GetInterface(int id) const {
    const auto found = interfaces_.find(id);
    return found == interfaces_.end() ? nullptr : found->second;
}

std::optional<View::LoadedTexture> View::TextureFor(const Rco::Node& node) {
    const auto [entry, is_new] = textures_.try_emplace(node.name);
    if (!is_new) return entry->second;
    const auto image = GetTexture(node.name);
    if (!image) {
        Log("view {}: {}: {}", name_, node.name, image.error());
    } else if (const auto texture = CreateTexture(*image)) {
        entry->second = LoadedTexture{
            *texture, {static_cast<float>(image->width), static_cast<float>(image->height), 0.0f}};
    }
    return entry->second;
}

// vsh.elf: PafBuildRcoWidget 0x35F82C.
std::unique_ptr<PhWidget> View::Build(const Rco::Node& node, std::vector<Init>& inits) {
    const LayoutTable& table = LayoutTable::Current();
    if (node.type == Rco::XMenu) {
        auto bar = std::make_unique<PhXmBar>(*resource_, node, table);
        bar->on_scroll = [] { PlayDefaultSound(DefaultSound::CategoryMove); };
        return bar;
    }
    if (node.type == Rco::XmList) {
        auto list = std::make_unique<PhXmList>(node.name, table);
        PhXmList* const widget = list.get();
        list->SetPosition(WidgetAttributes::Read(node).position.Resolve(table));
        list->on_scroll = [] { PlayDefaultSound(DefaultSound::CategoryMove); };
        list->on_push_sound = [] { PlayDefaultSound(DefaultSound::ListPush); };
        list->on_create_item =
            [this, widget, event = resource_->EventName(node, list_event::ScrollIn)](
                PhXmItem&, int index) { Raise(event, {.widget = widget, .index = index}); };
        list->on_focus_change =
            [this, widget, event = resource_->EventName(node, list_event::CursorMove)](
                int now, int before) {
                Raise(event, {.widget = widget, .index = now, .before = before});
            };
        list->on_push = [this, widget, event = resource_->EventName(node, list_event::Push)](
                            bool repeat) {
            Raise(event, {.widget = widget, .index = widget->current(), .repeat = repeat});
        };
        inits.push_back({widget, resource_->EventName(node, list_event::Init)});
        return list;
    }
    if (node.type == Rco::MenuList) {
        auto list = std::make_unique<PhMenuList>(node, table);
        PhMenuList* const widget = list.get();
        for (const std::uint32_t child : node.children) {
            const Rco::Node& item = resource_->node(child);
            if (item.type != Rco::MenuItem) {
                Log("view {}: menu {} has unsupported type {:#x}", name_, node.name, item.type);
                continue;
            }
            auto text = GetText(item);
            if (!text) Log("view {}: {}", name_, text.error());
            list->AddItem(text.value_or(u""));
        }
        list->on_scroll_sound = [] { PlayDefaultSound(DefaultSound::MenuMove); };
        list->on_push_sound = [] { PlayDefaultSound(DefaultSound::MenuPush); };
        list->on_push = [this, widget, event = resource_->EventName(node, menu_event::Push)](
                            int index) { Raise(event, {.widget = widget, .index = index}); };
        list->on_cursor_move =
            [this, widget, event = resource_->EventName(node, menu_event::CursorMove)](
                int index) { Raise(event, {.widget = widget, .index = index}); };
        inits.push_back({widget, resource_->EventName(node, menu_event::Init)});
        return list;
    }
    if (node.type == Rco::Plane) {
        auto plane = std::make_unique<PhPlane>(node, table);
        const auto attributes = WidgetAttributes::Read(node);
        plane->SetSize(attributes.size.Resolve(table));
        plane->SetColour(attributes.colour);
        plane->SetAnchor(attributes.anchor);
        if (const Rco::Node* const texture = resource_->TextureOf(node, plane_data::Texture)) {
            if (const auto loaded = TextureFor(*texture)) {
                plane->SetTexture(loaded->id, loaded->size);
            }
        }
        const std::uint32_t mode = node.U32(plane_data::Mode);
        plane->SetParts({.x = (mode & 1) != 0, .y = (mode & 2) != 0});
        for (const std::uint32_t child : node.children) {
            if (auto widget = Build(resource_->node(child), inits)) {
                plane->AddChild(std::move(widget));
            }
        }
        return plane;
    }
    if (node.type == Rco::TextBox) {
        auto text = std::make_unique<PhText>(node, table);
        auto words = GetText(node, plane_data::Texture);
        if (!words) Log("view {}: {}", name_, words.error());
        text->SetText(words.value_or(u""));
        return text;
    }
    Log("view {}: widget {} has unsupported type {:#x}", name_, node.name, node.type);
    return nullptr;
}

bool View::PageOpen(std::string_view name, int priority) {
    if (std::ranges::find(pages_, name, &OpenPage::name) != pages_.end()) return true;
    const Rco::Node* const page = resource_ ? resource_->Find(Rco::Page, name) : nullptr;
    if (!page) {
        Log("view {}: no page {}", name_, name);
        return false;
    }
    OpenPage open{.name = std::string(name),
                  .priority = priority < 0 ? priority_ : priority,
                  .place = page->place,
                  .serial = ++g_opened};
    std::vector<Init> inits;
    try {
        for (const std::uint32_t child : page->children) {
            if (auto widget = Build(resource_->node(child), inits)) {
                open.widgets.push_back(std::move(widget));
            }
        }
    } catch (const std::runtime_error& error) {
        Log("view {}: page {} is damaged: {}", name_, name, error.what());
        return false;
    }
    if (!inits.empty()) open.focus = inits.front().widget;
    pages_.push_back(std::move(open));
    Raise(resource_->EventName(*page, page_event::Init));
    for (const Init& init : inits) Raise(init.event, {.widget = init.widget});
    PageActivate(name);
    return true;
}

void View::PageActivate(std::string_view name) {
    const auto page = std::ranges::find(pages_, name, &OpenPage::name);
    if (page == pages_.end()) return;
    if (page->focus) page->focus->SetFocus();
    if (const Rco::Node* const node = resource_->Find(Rco::Page, name)) {
        Raise(resource_->EventName(*node, page_event::Activate));
    }
}

PhWidget* View::PageRoot(std::string_view name) const {
    const auto page = std::ranges::find(pages_, name, &OpenPage::name);
    return page == pages_.end() || page->widgets.empty() ? nullptr : page->widgets.front().get();
}

void View::Raise(const std::string& event, const EventArgs& args) {
    constexpr std::string_view kNative = "native:/";
    if (event.empty() || events_.empty()) return;
    const auto found = std::ranges::find_if(events_, [&](const ViewEvent& known) {
        return event.starts_with(kNative) && event.substr(kNative.size()) == known.name;
    });
    if (found == events_.end()) {
        Log("view {}: nothing handles event {}", name_, event);
        return;
    }
    found->call(this, args);
}

void View::DispatchKey(const KeyEvent& event, const FrameClock& clock) {
    PhWidget* const focused = PhWidget::Focused();
    if (!focused || !g_views) return;
    View* owner = nullptr;
    std::string cancel;
    for (const auto& view : g_views->views_) {
        for (const OpenPage& page : view->pages_) {
            if (std::ranges::none_of(page.widgets, [&](const auto& widget) {
                    return widget->Contains(focused);
                })) {
                continue;
            }
            const Rco::Node* const node = view->resource_->Find(Rco::Page, page.name);
            owner = view.get();
            if (node) cancel = view->resource_->EventName(*node, page_event::Cancel);
        }
    }
    focused->OnKeycode(event, clock);
    if (owner && event.pressed && event.code == Keycode::Cancel) {
        owner->Raise(cancel, {.widget = focused, .repeat = event.repeat});
    }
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
            } else if (step.type == Rco::AnimationFade && step.data.size() >= 20 &&
                       step.U16(0) == 0x409) {
                // A widget, then the time, curve and opacity.
                const auto target =
                    std::ranges::find(resource_->nodes(), step.U32(4), &Rco::Node::place);
                PhWidget* const widget =
                    target == resource_->nodes().end() ? nullptr : FindWidget(target->name);
                if (widget) {
                    widget->FadeTo(std::bit_cast<float>(step.U32(16)),
                                   std::bit_cast<float>(step.U32(8)), FrameClock::Current(),
                                   static_cast<Curve>(step.U32(12)));
                }
            } else if (step.type == Rco::AnimationEvent) {
                Raise(resource_->EventName(step));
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

std::expected<std::u16string, std::string> View::GetText(const Rco::Node& node,
                                                         std::size_t offset) const {
    if (!resource_) return std::unexpected(std::format("{} has no resource", name_));
    return resource_->TextOf(language_, node, offset);
}

void View::Load(ViewParam param, void (*loaded)(View&), void (*failed)()) {
    if (g_views) g_views->Load(std::move(param), loaded, failed);
}

void View::Unload(std::string_view name) {
    if (g_views) g_views->unloads_.emplace_back(name);
}

PhWidget* View::FindWidget(std::string_view name) const {
    for (const OpenPage& page : pages_) {
        for (const auto& widget : page.widgets) {
            if (PhWidget* const found = widget->Find(name)) return found;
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
    view->priority_ = param.priority;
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

void ViewTable::Load(ViewParam param, std::function<void(View&)> loaded,
                     std::function<void()> failed) {
    auto created = std::make_shared<std::unique_ptr<View>>();
    jobs_.Start([this, created, param = std::move(param)] { *created = Create(param); },
                [this, created, loaded = std::move(loaded), failed = std::move(failed)] {
                    if (!*created) {
                        if (failed) failed();
                        return;
                    }
                    View& view = *views_.emplace_back(std::move(*created));
                    if (view.callbacks_.start) view.callbacks_.start(&view);
                    if (loaded) loaded(view);
                });
}

void ViewTable::Update(const FrameClock& clock) {
    for (const std::string& name : std::exchange(unloads_, {})) Unload(name);
    for (const auto& view : views_) {
        view->Advance(clock.GetFrameTime() * 1000.0f);
        for (const auto& page : view->pages_) {
            for (const auto& widget : page.widgets) {
                widget->UpdateTimers(clock);
                widget->Update(clock);
            }
        }
    }
}

void ViewTable::Draw(DrawContext& context) const {
    // 0x3577E4.
    std::vector<const View::OpenPage*> pages;
    for (const auto& view : views_) {
        for (const auto& page : view->pages_) pages.push_back(&page);
    }
    std::ranges::sort(pages, {}, [](const View::OpenPage* page) {
        return std::tuple(-page->priority, page->place, page->serial);
    });
    for (const View::OpenPage* const page : pages) {
        for (const auto& widget : page->widgets) widget->Draw(context);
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
