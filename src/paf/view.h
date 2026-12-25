#pragma once

#include "gfx/image.h"
#include "paf/export.h"
#include "paf/module.h"
#include "paf/rco.h"
#include "paf/widget.h"

#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace paf {

class JobQueue;
class View;
struct SoundClip;
class PhControl;

// What the shell plays without being asked to, by the place of its name in the
// firmware's views.
enum class DefaultSound {
    ControlPush,   // 0xE4: a button or an edit box
    ControlMove,   // 0xEC: from one to another
    CategoryMove,  // 0xF8: left or right in the XMB
    ListPush,      // 0xFC: choosing a row of a list
    MenuPush,      // 0x118: the same in a menu
    MenuMove,      // 0x11C: up or down in a menu
};

// The table a module registers for its views, normally as interface 1.
struct ViewCallbacks {
    void (*init)(View*);   // worker thread, after the module and RCO are loaded
    void (*start)(View*);  // main thread, just before the loaded callback
    // Called by 0x357B40. When the firmware does so has not been traced, so
    // nothing calls this yet.
    void (*unknown2)(View*);
    void (*stop)(View*);   // before the view is destroyed
};

// What an event is about. Most events only use some of this.
struct EventArgs {
    PhWidget* widget = nullptr;
    int index = -1;       // the row, for lists
    int before = -1;      // the row that was focused before
    bool repeat = false;  // from a button that is held down
};

// Connects the name of an event in the resource to code.
struct ViewEvent {
    std::string_view name;  // without the leading native:/
    void (*call)(View*, const EventArgs&);
};

struct ViewParam {
    std::string name;
    std::string module;    // firmware path; may be empty
    std::string resource;  // firmware path; may be empty
    int callbacks_interface = 1;
    int priority = 100;  // of its pages: see View::PageOpen
};

// A named plugin instance: a module, its resources and its interfaces.
// vsh.elf: constructor 0x365AD0.
class PAF_API View {
public:
    ~View();
    View(const View&) = delete;
    View& operator=(const View&) = delete;

    // A loaded view, or null.
    static View* Find(std::string_view name);
    // For plugins: loads a view through the shell's table. `loaded` is a plain
    // function so that nothing the plugin allocated outlives it.
    static void Load(ViewParam param, void (*loaded)(View&), void (*failed)() = nullptr);
    // For plugins: destroys a view before the next frame is drawn, so a view may
    // ask this for itself.
    static void Unload(std::string_view name);
    // Sends a key to the focused widget, then a cancel to its page. Main thread.
    static void DispatchKey(const KeyEvent& event, const FrameClock& clock);

    const std::string& name() const { return name_; }
    const Rco* resource() const { return resource_ ? &*resource_ : nullptr; }
    void SetInterface(int id, void* table) { interfaces_[id] = table; }
    void* GetInterface(int id) const;

    // Decodes an image from the resource.
    std::expected<gfx::Image, std::string> GetTexture(std::string_view name) const;

    struct LoadedTexture {
        gfx::TextureId id;
        Vec3 size;
    };
    // The renderer's copy of a texture in the resource, kept with the view. Main thread.
    std::optional<LoadedTexture> Texture(std::string_view name);

    // A string in the system language.
    std::expected<std::u16string, std::string> GetString(std::string_view name) const;
    // The string that a node of the resource refers to. See Rco::TextOf.
    std::expected<std::u16string, std::string> GetText(const Rco::Node& node,
                                                       std::size_t offset = 0) const;

    // Plays a sound from the resource. 0x35DE60. Main thread.
    void PlaySound(std::string_view name, float volume = 1.0f);
    // Chooses a default sound. The firmware stores one per view, all set by a hook
    // of basic_plugins (0x6ED4) to the same names. Main thread.
    static void SetDefaultSound(DefaultSound which, std::string view, std::string name);
    static void PlayDefaultSound(DefaultSound which);

    // Builds a page's widgets from the resource, raises the events it names, and
    // focuses its list if it is one of its own. False, with the reason logged,
    // if it has no such page. Opening an open page does nothing. Main thread.
    // Pages with a lower priority lie on top; -1 takes the view's own. 0x364CE8.
    bool PageOpen(std::string_view name, int priority = -1);
    // Gives an open page the focus and raises its onActivate. 0x364808.
    void PageActivate(std::string_view name);
    // The first widget of an open page, or null. 0x36474C.
    PhWidget* PageRoot(std::string_view name) const;
    void PageClose(std::string_view name);
    // Puts a widget that is not in the resource on an open page, above the others.
    // Null, with the widget gone, if the page is not open. 0x3CEC3833 of paf makes
    // empty pages for this.
    PhWidget* PageAdd(std::string_view name, std::unique_ptr<PhWidget> widget);
    // Whether a widget is still on a page of any view. It may have been deleted.
    static bool IsAlive(const PhWidget* widget);
    // A widget on any open page, or null.
    PhWidget* FindWidget(std::string_view name) const;

    // The table must outlive the view.
    void SetEvents(std::span<const ViewEvent> events) { events_ = events; }
    // Starts an animation from the resource. Only its delays, fades and events do
    // anything. Main thread.
    bool PlayAnimation(std::string_view name);

    // How a plugin reports to whoever loaded it. vsh.elf: paf_0x728BFDFC.
    void SetListener(std::function<void(int)> listener) { listener_ = std::move(listener); }
    void Notify(int message);

private:
    friend class ViewTable;
    View() = default;

    std::string name_;
    std::uint16_t language_ = 0;
    std::shared_ptr<Module> module_;
    std::optional<Rco> resource_;
    std::map<std::string, std::shared_ptr<const SoundClip>, std::less<>> sounds_;
    std::map<int, void*> interfaces_;
    struct OpenPage {
        std::string name;
        std::vector<std::unique_ptr<PhWidget>> widgets;
        PhWidget* focus = nullptr;  // its list, if any
        int priority = 0;
        std::uint32_t place = 0;  // in the resource
        unsigned serial = 0;      // when it was opened
    };
    std::vector<OpenPage> pages_;
    struct Init {
        PhWidget* widget;
        std::string event;
    };
    // Makes a widget with those below it. Null, logged, if it is of a type we lack.
    std::unique_ptr<PhWidget> Build(const Rco::Node& node, std::vector<Init>& inits);
    void Raise(const std::string& event, const EventArgs& args = {});
    // Connects a button or an edit box to its events, which start at `events`.
    void Connect(PhControl& control, const Rco::Node& node, std::size_t events);
    void MoveFocus(const PhControl& from, Keycode direction);
    struct Playing {
        const Rco::Node* animation;
        std::size_t step;
        float wait_ms;
    };
    void Advance(float ms);
    std::map<std::string, std::optional<LoadedTexture>, std::less<>> textures_;
    int priority_ = 0;
    std::vector<Playing> playing_;
    std::span<const ViewEvent> events_;
    std::function<void(int)> listener_;
    ViewCallbacks callbacks_{};
    bool initialised_ = false;
};

// Loads views in the background and owns them. Main thread only.
class PAF_API ViewTable {
public:
    // `language` is a CELL_SYSUTIL_LANG number, such as 1 for US English.
    ViewTable(ModuleTable& modules, const platform::PathResolver& resolver, JobQueue& jobs,
              std::uint16_t language);
    ~ViewTable();
    ViewTable(const ViewTable&) = delete;
    ViewTable& operator=(const ViewTable&) = delete;

    // `loaded` runs on the main thread, and only if loading succeeds. A failed
    // view is logged and never becomes visible to View::Find.
    void Load(ViewParam param, std::function<void(View&)> loaded = {},
              std::function<void()> failed = {});
    void Unload(std::string_view name);
    void Update(const FrameClock& clock);  // advances every open widget
    void Draw(DrawContext& context) const;

private:
    friend class View;
    std::unique_ptr<View> Create(const ViewParam& param) const;

    ModuleTable& modules_;
    const platform::PathResolver& resolver_;
    JobQueue& jobs_;
    std::uint16_t language_;
    std::vector<std::unique_ptr<View>> views_;
    std::vector<std::string> unloads_;  // waiting for the next update
};

}  // namespace paf
