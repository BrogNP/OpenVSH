#pragma once

#include "paf/job.h"
#include "paf/view.h"

#include <cstdint>
#include <functional>

namespace vsh {

// The path from the first frame to a visible XMB, for cooperation mode 0.
// See docs/research/startup.md, sections 3 to 5.
class Startup {
public:
    enum class Phase { Loading, XmbMissing, XmbShown };

    // `boot_sequence` false goes straight to the XMB, for development.
    Startup(paf::ViewTable& views, paf::JobQueue& jobs, bool boot_sequence = true)
        : views_(views), jobs_(jobs), boot_sequence_done_(!boot_sequence) {}
    ~Startup();
    Startup(const Startup&) = delete;
    Startup& operator=(const Startup&) = delete;

    void Begin();
    Phase phase() const { return phase_; }
    // See vsh::Login.
    void Login(std::uint32_t user);

private:
    void LoadBasePlugins();  // 0xD1F7C
    void StartBootSequence(paf::View& render);  // 0xCD628
    void OnBootSequenceDone();                  // 0xD01B4
    void TryGate();          // 0xCA06C
    void HandOff();          // 0xCF368
    void ShowXmb();          // 0xCD948
    void LoginUser();
    void LoadXmb(std::function<void(paf::View&)> loaded = {});
    void FinishLogin(std::uint32_t user);       // 0xD8EE0

    paf::ViewTable& views_;
    paf::JobQueue& jobs_;
    bool startup_job_pending_ = false;   // 0x70F182
    bool base_plugins_pending_ = false;  // 0x70F183
    bool boot_sequence_running_ = false;  // 0x70F185
    bool boot_sequence_done_;             // 0x70F181
    bool login_running_ = false;          // 0x7110F8
    Phase phase_ = Phase::Loading;
};

}  // namespace vsh
