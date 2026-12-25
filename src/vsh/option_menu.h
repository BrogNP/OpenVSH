#pragma once

#include "paf/export.h"
#include "paf/timer.h"
#include "paf/view.h"

#include <string_view>

namespace vsh {

// The panel that slides in from the right with a list of choices. A plugin lays the
// choices out as a page: a plane <name> that holds the planes <name>_BG0 and
// <name>_BG1 and the menu <name>_LowerMenu. The panel gives them their looks.
// vsh.elf: vsh::OptionMenu and vshcommon, 0x345000 to 0x34A400. Only one level and
// the lower menu exist so far.
class PAF_API OptionMenu {
public:
    // Opens a page of the view as the panel. `x` is the layout id of where it goes.
    // `plane` names the plane if it is not the page's root, as on a page with several.
    // False, with nothing changed, if a panel is still there. 0x3499F8.
    static bool Open(paf::View& view, std::string_view page, std::uint32_t x,
                     std::string_view plane = {});
    // Slides the panel out and gives another page of the view the focus. Does
    // nothing if the panel shows some other page. 0x349C10.
    static void Close(paf::View& view, std::string_view page, std::string_view next);
    // Also true while the panel slides out. 0x346CB4.
    static bool IsAlive();

    // Once a frame, after the views.
    static void Update(const paf::FrameClock& clock);
};

}  // namespace vsh
