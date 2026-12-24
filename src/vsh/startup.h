#pragma once

#include "paf/job.h"
#include "paf/view.h"

namespace vsh {

// The XMB's interface on xmb_plugin, 'XMB2'. Only the first entry is known.
inline constexpr int kXmbInterface = 0x584D4232;
struct XmbInterface {
    void (*show)(int mode);  // 0x10 normally, 0x11 in some restart cases
};

// The path from the first frame to a visible XMB, for cooperation mode 0.
// See docs/research/startup.md, sections 3 to 5.
class Startup {
public:
    enum class Phase { Loading, XmbMissing, XmbShown };

    Startup(paf::ViewTable& views, paf::JobQueue& jobs) : views_(views), jobs_(jobs) {}

    void Begin();
    Phase phase() const { return phase_; }

private:
    void LoadBasePlugins();  // 0xD1F7C
    void TryGate();          // 0xCA06C
    void HandOff();          // 0xCF368
    void ShowXmb();          // 0xCD948

    paf::ViewTable& views_;
    paf::JobQueue& jobs_;
    bool startup_job_pending_ = false;   // 0x70F182
    bool base_plugins_pending_ = false;  // 0x70F183
    Phase phase_ = Phase::Loading;
};

}  // namespace vsh
