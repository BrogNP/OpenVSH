#include "vsh/message_dialog.h"

#include "paf/custom_render.h"
#include "paf/layout_table.h"

#include <algorithm>
#include <optional>
#include <utility>

namespace vsh {
namespace {

// The layout ids of each place, from the tables at 0x6FB0B0 and 0x6FAA0C, and then those
// they share.
struct Layout {
    std::uint32_t x, text_width, text_height;  // at most, for the last
};
constexpr Layout kMiddle{0, 0x9C, 0x9D}, kBeside{0xAC, 0xAE, 0xAF};
constexpr std::uint32_t kAboveButtons = 0x9E, kBetweenButtons = 0x9F;
constexpr std::uint32_t kLineSpacing = 0xA0, kTextSize = 0x14;
constexpr float kBackMs = 350.0f, kBarsMs = 500.0f, kContentMs = 250.0f, kCloseMs = 200.0f;
constexpr float kBarAlpha = 0.7f;

constexpr std::uint32_t kBarY = 0xBD, kBarWidth = 0x07;  // 0x387BA4
constexpr float kBarHeight = 1.0f;
// The part of the line's image that it opens to: its bright middle.
constexpr float kSweepStart = 0.496667f, kSweepLength = 0.006667f;
constexpr float kLayoutMs = 16.0f;  // 0x3865C0
constexpr paf::Vec3 kScreen{1920.0f, 1080.0f, 0.0f};

std::u16string SystemString(const char* name) {
    const paf::View* const system = paf::View::Find("system_plugin");
    return system ? system->GetString(name).value_or(u"") : u"";
}

std::vector<const char*> ButtonNames(MessageDialog::Type type) {
    switch (type) {
        case MessageDialog::Type::YesNo: return {"msg_yes", "msg_no"};
        case MessageDialog::Type::Ok: return {"msg_ok"};
        default: return {};
    }
}

}  // namespace

MessageDialog* MessageDialog::Open(paf::View& view, std::string_view page, Param param) {
    const bool keys = param.type != Type::Empty;
    std::unique_ptr<MessageDialog> dialog(new MessageDialog(std::move(param)));
    auto* const placed =
        static_cast<MessageDialog*>(view.PageAdd(page, std::move(dialog)));
    if (placed && keys) {
        placed->before_ = paf::PhWidget::Focused();
        placed->SetFocus();
    }
    return placed;
}

// 0x386100 makes the parts, and 0x3866FC and 0x385CAC style them.
MessageDialog::MessageDialog(Param param)
    : paf::PhWidget("mbox"),
      type_(param.type),
      deep_(param.deep),
      place_(param.place),
      closed_(std::move(param.closed)),
      text_("mbox_label"),
      wait_ms_(kLayoutMs) {
    const paf::LayoutTable& table = paf::LayoutTable::Current();
    const Layout& layout = place_ == Place::Beside ? kBeside : kMiddle;
    if (place_ == Place::Beside) SetPosition({table.Grid(layout.x), 0.0f, 0.0f});
    text_.SetSize(table.Grid(kTextSize));
    text_.SetAnchor(paf::anchor::Centre | paf::anchor::Top);
    text_.SetAlignment(paf::anchor::Left);
    text_.SetBox(table.Grid(layout.text_width), 0.0f);
    text_.SetWrap(true, table.Grid(kLineSpacing));
    text_.SetShadow(paf::kTextShadow, paf::kTextShadowGrey);
    text_.SetText(std::move(param.text));

    for (const char* const name : ButtonNames(type_)) {
        auto button = std::make_unique<paf::PhButton>(name);
        button->SetText(SystemString(name));
        buttons_.push_back(std::move(button));
    }
    if (!buttons_.empty()) {
        focus_ = std::min<std::size_t>(std::max(param.focus, 0), buttons_.size() - 1);
    }

    // 0x386D24. The text hangs from the top of its part, as one block in the middle
    // whose lines start together, and the buttons stand at the bottom.
    // The console scrolls a text that is too tall. Nothing here has one yet.
    float height = std::min(text_.extent().y, table.Grid(layout.text_height));
    if (!buttons_.empty()) {
        const float button_height = buttons_.front()->text().extent().y;
        height += table.Grid(kAboveButtons) + button_height;
        float total = table.Grid(kBetweenButtons) * static_cast<float>(buttons_.size() - 1);
        for (const auto& button : buttons_) total += button->text().extent().x;
        const float y = (button_height - height) * 0.5f;
        float x = -total * 0.5f;
        for (const auto& button : buttons_) {
            const float width = button->text().extent().x;
            button->SetPosition({x + width * 0.5f, y, 0.0f});
            x += width + table.Grid(kBetweenButtons);
        }
    }
    text_.SetPosition({(text_.box().x - text_.extent().x) * 0.5f, height * 0.5f, 0.0f});
}

MessageDialog::~MessageDialog() = default;

void MessageDialog::Close() {
    if (closing_) return;
    closing_ = true;
    wait_ms_ = 0.0f;
    const paf::FrameClock& clock = paf::FrameClock::Current();
    for (paf::AnimatedValue* const part : {&back_, &bars_, &content_}) {
        // Something to fade, so that it counts as closed only after that.
        if (part->value() <= 0.0f) part->Set(0.001f);
        part->MoveTo(0.0f, kCloseMs, clock, paf::Curve::Linear);
    }
    if (Focused() == this) {
        PhWidget::ClearFocus();
        if (paf::View::IsAlive(before_)) const_cast<paf::PhWidget*>(before_)->SetFocus();
    }
}

void MessageDialog::Finish(int result) {
    const auto call = std::exchange(closed_, nullptr);
    Close();
    if (call) call(result);
}

// 0x381D14, 0x388240 and 0x38877C.
void MessageDialog::OnKeycode(const paf::KeyEvent& event, const paf::FrameClock&) {
    if (closing_ || wait_ms_ > 0.0f || !event.pressed) return;
    const auto move = [&](bool possible, int by) {
        if (!possible) return;
        focus_ += by;
        paf::View::PlayDefaultSound(paf::DefaultSound::ControlMove);
    };
    switch (event.code) {
        case paf::Keycode::Left: return move(focus_ > 0, -1);
        case paf::Keycode::Right: return move(focus_ + 1 < buttons_.size(), 1);
        case paf::Keycode::Decide:
            if (event.repeat || buttons_.empty()) return;
            paf::View::PlayDefaultSound(paf::DefaultSound::ControlPush);
            return Finish(static_cast<int>(focus_));
        case paf::Keycode::Cancel:
            if (event.repeat) return;
            basic_plugins::PlaySound("snd_cancel");
            return Finish(kCancelled);
        default: return;
    }
}

void MessageDialog::Update(const paf::FrameClock& clock) {
    colour_.Update(clock);
    if (wait_ms_ > 0.0f) {
        wait_ms_ -= clock.GetFrameTime() * 1000.0f;
        if (wait_ms_ > 0.0f) return;
        // 0x387BA4.
        back_.MoveTo(1.0f, kBackMs, clock);
        bars_.MoveTo(1.0f, kBarsMs, clock, paf::Curve::Linear);
        sweep_.MoveTo(1.0f, kContentMs, clock);
        content_.MoveTo(1.0f, kContentMs, clock, paf::Curve::Linear);
    }
    for (paf::AnimatedValue* const part : {&back_, &bars_, &sweep_, &content_}) {
        part->Update(clock);
    }
    text_.Update(clock);
    for (std::size_t i = 0; i < buttons_.size(); ++i) {
        buttons_[i]->SetLit(focused() && i == focus_);
        buttons_[i]->Update(clock);
    }
}

void MessageDialog::DrawBar(paf::DrawContext& context, const paf::Vec3& centre) const {
    const auto bar = paf::DefaultTexture("tex_msgdialog_bar");
    const float alpha = bars_.value() * kBarAlpha;
    if (!bar || alpha < paf::kMinAlpha) return;
    const float open = sweep_.value();
    paf::DrawSprite(context, bar->id, centre,
                    {paf::LayoutTable::Current().Grid(kBarWidth), kBarHeight, 0.0f},
                    {1.0f, 1.0f, 1.0f, alpha},
                    {kSweepStart * open, 0.0f, 1.0f + (kSweepLength - 1.0f) * open, 1.0f});
}

void MessageDialog::DrawAt(paf::DrawContext& context, const paf::Vec3& at) const {
    if (wait_ms_ > 0.0f) return;
    // Background type 1, for the questions beside an icon, has no picture and no colour.
    const float back = place_ == Place::Beside ? 0.0f : back_.value() * back_limit_;
    if (back * context.alpha >= paf::kMinAlpha) {
        const paf::Vec3 middle{0.0f, 0.0f, at.z};
        const auto colour = colour_.value();
        if (const auto image =
                paf::DefaultTexture(deep_ ? "tex_msgdialog_bg_deep" : "tex_msgdialog_bg")) {
            paf::DrawSprite(context, image->id, middle, kScreen,
                            {colour[0], colour[1], colour[2], colour[3] * back});
        }
        if (const auto image = paf::DefaultTexture("tex_msgdialog_bg2"); image && !deep_) {
            paf::DrawSoftened(context, image->id, middle, kScreen, {1.0f, 1.0f, 1.0f, back});
        }
    }
    const paf::Vec3 from{at.x + position().x, at.y + position().y, at.z + position().z};
    // The lines cross the whole screen wherever the text is.
    const float bar_y = paf::LayoutTable::Current().Grid(kBarY);
    for (const float y : {bar_y, -bar_y}) DrawBar(context, {at.x, from.y + y, from.z});
    const float above = std::exchange(context.alpha, context.alpha * content_.value());
    text_.DrawAt(context, from);
    for (const auto& button : buttons_) button->DrawAt(context, from);
    context.alpha = above;
}

}  // namespace vsh
