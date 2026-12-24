// paf_ext.sprx: PAF's players for films and sound. Only what the boot sound
// needs of PhMicon exists.
#include "paf_ext/ac3.h"
#include "paf_ext/interface.h"
#include "paf/export.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/sound.h"
#include "platform/path_resolver.h"

#include <algorithm>
#include <utility>

namespace {

using namespace paf_ext;

class SoundMicon : public Micon, public paf::SoundStream {
public:
    SoundMicon(std::vector<std::uint8_t> file, Ac3Decoder decoder, paf::SoundOutput& output)
        : file_(std::move(file)), decoder_(std::move(decoder)), output_(output) {
        output_.Add(*this);
    }
    ~SoundMicon() override { output_.Remove(*this); }

    void Mix(std::span<float> samples, int channels) override {
        const auto to = static_cast<std::size_t>(channels);
        const auto from = static_cast<std::size_t>(decoder_.channels());
        for (std::size_t at = 0; at + to <= samples.size(); at += to) {
            if (used_ == decoded_.size()) {
                used_ = 0;
                if (!decoder_.Decode(decoded_)) {
                    decoded_.clear();
                    return;
                }
            }
            // Both use the same order, and the caller picks a file that fits.
            for (std::size_t i = 0; i < std::min(from, to); ++i) {
                samples[at + i] += decoded_[used_ + i];
            }
            used_ += from;
        }
    }

private:
    std::vector<std::uint8_t> file_;  // the decoder reads from it
    Ac3Decoder decoder_;
    paf::SoundOutput& output_;
    std::vector<float> decoded_;
    std::size_t used_ = 0;
};

std::unique_ptr<Micon> Play(std::string_view path) {
    paf::SoundOutput* const output = paf::SoundOutput::Current();
    const platform::PathResolver* const resolver = platform::PathResolver::Current();
    if (!output || !resolver) return nullptr;
    auto file = resolver->Read(path);
    if (!file) {
        paf::Log("paf_ext: {}", file.error());
        return nullptr;
    }
    auto decoder = Ac3Decoder::Open(*file);
    if (!decoder) {
        paf::Log("paf_ext: {}: {}", path, decoder.error());
        return nullptr;
    }
    return std::make_unique<SoundMicon>(std::move(*file), std::move(*decoder), *output);
}

Interface g_interface{.play = Play};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(kInterface, &g_interface);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
