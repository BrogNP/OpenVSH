#pragma once

#include "paf/controls.h"
#include "paf/export.h"
#include "paf/view.h"
#include "paf/widget.h"
#include "vsh/system_colour.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace vsh {

// A message over the whole screen between two lines, with the buttons that answer it.
// vsh.elf: vsh::MessageDialog and vshcommon_0x33C12393, 0x381000 to 0x38A000.
// docs/research/dialogs.md.
class PAF_API MessageDialog : public paf::PhWidget {
public:
    // Only the ones that something uses, by the firmware's numbers.
    enum class Type {
        YesNo = 0,
        Ok = 1,
        Message = 2,  // no button; cancel closes it
        Empty = 3,    // for a page to put its own things on; no keys
    };
    enum Answer { kYes = 0, kNo = 1, kOk = 0, kCancelled = -1 };

    // Firmware kinds 0 and 2, which also differ in what is behind them.
    enum class Place {
        Middle,  // over a dimmed screen
        Beside,  // right of an icon that stays, with nothing behind the text
    };

    struct Param {
        std::u16string text;
        Type type = Type::Message;
        // Called once with the number of the button, or kCancelled. It may open another.
        std::function<void(int)> closed = {};
        int focus = 0;      // the button it starts on
        bool deep = false;  // a darker back, over another dialog
        Place place = Place::Middle;
    };
    // Puts it on an open page. The page owns it. Null if the page is not open.
    static MessageDialog* Open(paf::View& view, std::string_view page, Param param);

    ~MessageDialog() override;

    // Fades it out without an answer. 0x382D9C.
    void Close();
    // Of what is behind the text and the lines. 0x389258.
    void SetBackAlpha(float alpha) { back_limit_ = alpha; }

    bool focused() const { return Focused() == this; }
    bool modal() const override { return !buttons_.empty() || type_ == Type::Message; }
    bool finished() const override { return closing_ && content_.value() <= 0.0f; }
    void OnKeycode(const paf::KeyEvent& event, const paf::FrameClock& clock) override;
    void Update(const paf::FrameClock& clock) override;
    void DrawAt(paf::DrawContext& context, const paf::Vec3& at) const override;

private:
    explicit MessageDialog(Param param);
    void Finish(int result);
    void DrawBar(paf::DrawContext& context, const paf::Vec3& centre) const;

    Type type_;
    bool deep_;
    Place place_;
    std::function<void(int)> closed_;
    paf::PhText text_;
    std::vector<std::unique_ptr<paf::PhButton>> buttons_;
    std::size_t focus_ = 0;
    const paf::PhWidget* before_ = nullptr;  // what had the focus
    float wait_ms_;
    bool closing_ = false;
    float back_limit_ = 1.0f;
    SystemColour colour_;
    paf::AnimatedValue back_{0.0f}, bars_{0.0f}, content_{0.0f};
    paf::AnimatedValue sweep_{0.0f};  // how far the lines have opened
};

}  // namespace vsh
