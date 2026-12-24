#pragma once

#include "paf/export.h"
#include "paf/module.h"
#include "paf/rco.h"
#include "paf/widget.h"

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace paf {

class JobQueue;
class View;

// The table a module registers for its views, normally as interface 1.
struct ViewCallbacks {
    void (*init)(View*);   // worker thread, after the module and RCO are loaded
    void (*start)(View*);  // main thread, just before the loaded callback
    // Called by 0x357B40. When the firmware does so has not been traced, so
    // nothing calls this yet.
    void (*unknown2)(View*);
    void (*stop)(View*);   // before the view is destroyed
};

struct ViewParam {
    std::string name;
    std::string module;    // firmware path; may be empty
    std::string resource;  // firmware path; may be empty
    int callbacks_interface = 1;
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

    const std::string& name() const { return name_; }
    const Rco* resource() const { return resource_ ? &*resource_ : nullptr; }
    void SetInterface(int id, void* table) { interfaces_[id] = table; }
    void* GetInterface(int id) const;

    // Builds a page's widgets from the resource. False, with the reason logged,
    // if it has no such page. Opening an open page does nothing. Main thread.
    bool PageOpen(std::string_view name);
    // A widget on any open page, or null.
    PhWidget* FindWidget(std::string_view name) const;

private:
    friend class ViewTable;
    View() = default;

    std::string name_;
    std::shared_ptr<Module> module_;
    std::optional<Rco> resource_;
    std::map<int, void*> interfaces_;
    struct OpenPage {
        std::string name;
        std::vector<std::unique_ptr<PhWidget>> widgets;
    };
    std::vector<OpenPage> pages_;
    ViewCallbacks callbacks_{};
    bool initialised_ = false;
};

// Loads views in the background and owns them. Main thread only.
class PAF_API ViewTable {
public:
    ViewTable(ModuleTable& modules, const platform::PathResolver& resolver, JobQueue& jobs);
    ~ViewTable();
    ViewTable(const ViewTable&) = delete;
    ViewTable& operator=(const ViewTable&) = delete;

    // `loaded` runs on the main thread, and only if loading succeeds. A failed
    // view is logged and never becomes visible to View::Find.
    void Load(ViewParam param, std::function<void(View&)> loaded = {});
    void Unload(std::string_view name);
    void Update(const FrameClock& clock);  // advances every open widget
    void Draw(DrawContext& context) const;

private:
    friend class View;
    std::unique_ptr<View> Create(const ViewParam& param) const;

    ModuleTable& modules_;
    const platform::PathResolver& resolver_;
    JobQueue& jobs_;
    std::vector<std::unique_ptr<View>> views_;
};

}  // namespace paf
