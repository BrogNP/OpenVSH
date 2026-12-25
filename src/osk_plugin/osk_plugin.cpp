// osk_plugin.sprx: the window around the on-screen keyboard. docs/research/osk.md.
#include "osk_plugin/interface.h"

#include "paf/controls.h"
#include "paf/custom_render.h"
#include "paf/export.h"
#include "paf/module.h"
#include "paf/text.h"
#include "paf/view.h"

#include <array>
#include <memory>
#include <optional>
#include <string>

namespace {

using paf::Curve;
using paf::FrameClock;
using paf::Vec3;

constexpr const char* kPage = "phonekey8";
constexpr const char* kRoot = "osk_base_point";

// 0x55D8 and 0x52D8: as the keyboard itself, it rises into place and sinks and fades.
constexpr float kMoveMs = 150.0f;
constexpr Vec3 kSunk{0.0f, -10.0f, 0.0f};
constexpr float kDarkMs = 1000.0f;  // 0x161CC
constexpr float kDark = 0.7f;       // the colours of `bg` and `bg2`
constexpr Vec3 kScreen{1920.0f, 1080.0f, 0.0f};
constexpr float kCaretWidth = 2.0f;

constexpr char16_t kEndMark = 0x25C1;  // style 0x49, drawn by vsh.elf 0x392AB4

paf::View* g_view = nullptr;

float Grid(std::uint32_t id) { return paf::LayoutTable::Current().Grid(id); }

// Where the window for all the keys differs from the page, which has the sizes for the
// keypad of a phone: 0x59E4.
struct Tile {
    const char* name;
    std::uint32_t x, width;  // layout ids, or 0 to keep it
};
constexpr Tile kTiles[] = {
    {"osk_base0x1", 0, 0xBEF},     {"osk_base0x2", 0xBBF, 0},  {"osk_base1x1", 0, 0xBF0},
    {"osk_base1x2", 0xBC0, 0},     {"osk_base2x1", 0, 0xBF1},  {"osk_base2x2", 0xBC1, 0},
    {"osk_base2x3", 0xBC2, 0},     {"osk_base3x1", 0, 0xBF2},  {"osk_base3x2", 0xBC3, 0},
    {"osk_base4x1", 0, 0xBF3},     {"osk_base4x2", 0xBC4, 0},
};

// For the window of a text with three lines.
constexpr const char* kUnused[] = {"osk_base1x0_3L", "osk_base1x1_3L", "osk_base1x2_3L"};

// What dims the screen, the text with its caret, and when to go.
class Window final : public paf::PhWidget {
public:
    Window(paf::PhPlane& root, paf::PhText* title, paf::PhText* text)
        : PhWidget("osk_window"), root_(root), title_(title), text_(text) {
        white_ = paf::CreateTexture({1, 1, 1, {0xFF, 0xFF, 0xFF, 0xFF}});
        if (text_) before_caret_.SetSize(text_->size());
        before_caret_.SetAnchor(paf::anchor::Left | paf::anchor::Top);
        Open();
    }
    ~Window() override {
        if (white_) paf::ReleaseTexture(*white_);
    }

    void Update(const FrameClock& clock) override {
        dark_.Update(clock);
        const paf::PhEditBox* const box = Box();
        if (closing_) {
            if (box) return Open();
            closed_ms_ += clock.GetFrameTime() * 1000.0f;
            if (closed_ms_ >= kMoveMs && !unloading_) {
                unloading_ = true;
                paf::View::Unload(g_view->name());
            }
            return;
        }
        if (!box) return Close();
        if (text_) text_->SetText(box->shown() + kEndMark);
        before_caret_.SetText(box->shown().substr(0, box->caret()));
    }

    // Drawn before the window, over the whole screen.
    void DrawAt(paf::DrawContext& context, const Vec3&) const override {
        if (!white_ || dark_.value() * context.alpha < paf::kMinAlpha) return;
        const float dark = kDark * dark_.value();
        paf::DrawSoftened(context, *white_, {}, kScreen, {1.0f, 1.0f, 1.0f, dark});
        paf::DrawSprite(context, *white_, {}, kScreen, {0.0f, 0.0f, 0.0f, dark});
    }

    void DrawCaret(paf::DrawContext& context, const Vec3& at) const {
        const paf::PhEditBox* const box = Box();
        if (!white_ || !text_ || !box || !box->caret_shown()) return;
        const float size = text_->size();
        paf::DrawSprite(context, *white_,
                        {at.x + text_->position().x + before_caret_.extent().x,
                         at.y + text_->position().y - size * 0.5f, at.z},
                        {kCaretWidth, size, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f});
    }

private:
    static const paf::PhEditBox* Box() {
        const paf::PhEditBox* const box = paf::PhEditBox::Editing();
        return box && !box->title().empty() ? box : nullptr;
    }

    void Open() {
        const FrameClock& clock = FrameClock::Current();
        closing_ = false;
        closed_ms_ = 0.0f;
        root_.SetPosition(osk_plugin::kCorner);
        root_.alpha.Set(0.0f);
        root_.FadeTo(1.0f, kMoveMs, clock, Curve::Linear);
        root_.offset.Set(kSunk);
        root_.offset.MoveTo({}, kMoveMs, clock, Curve::SquareRoot);
        dark_.MoveTo(1.0f, kDarkMs, clock, Curve::Linear);
        if (const paf::PhEditBox* const box = Box(); box && title_) title_->SetText(box->title());
    }

    void Close() {
        const FrameClock& clock = FrameClock::Current();
        closing_ = true;
        closed_ms_ = 0.0f;
        root_.FadeTo(0.0f, kMoveMs, clock, Curve::Linear);
        root_.offset.MoveTo(kSunk, kMoveMs, clock, Curve::SquareRoot);
        dark_.MoveTo(0.0f, kMoveMs, clock, Curve::Linear);
    }

    paf::PhPlane& root_;
    paf::PhText* title_;
    paf::PhText* text_;
    paf::PhText before_caret_{"osk_before_caret"};  // never drawn, only measured
    std::optional<gfx::TextureId> white_;
    paf::AnimatedValue dark_{0.0f};
    bool closing_ = false, unloading_ = false;
    float closed_ms_ = 0.0f;
};

// Above the parts of the page.
class Caret final : public paf::PhWidget {
public:
    explicit Caret(const Window& window) : PhWidget("osk_caret"), window_(window) {}
    void DrawAt(paf::DrawContext& context, const Vec3& at) const override {
        window_.DrawCaret(context, at);
    }

private:
    const Window& window_;
};

void Start(paf::View* view) {
    view->PageOpen(kPage);
    auto* const root = dynamic_cast<paf::PhPlane*>(view->FindWidget(kRoot));
    auto* const dark = view->FindWidget("bg");
    if (!root || !dark) return paf::View::Unload(view->name());
    for (const Tile& tile : kTiles) {
        auto* const plane = dynamic_cast<paf::PhPlane*>(view->FindWidget(tile.name));
        if (!plane) continue;
        Vec3 at = plane->position(), size = plane->size();
        if (tile.x) at.x = Grid(tile.x);
        if (tile.width) size.x = Grid(tile.width);
        plane->SetPosition(at);
        plane->SetSize(size);
    }
    for (const char* const name : kUnused) {
        if (paf::PhWidget* const part = view->FindWidget(name)) {
            part->FadeTo(0.0f, 0.0f, FrameClock::Current(), Curve::Linear);
        }
    }
    auto* const title = dynamic_cast<paf::PhText*>(view->FindWidget("text11"));
    auto* const text = dynamic_cast<paf::PhText*>(view->FindWidget("text0"));
    constexpr std::array kWhite{1.0f, 1.0f, 1.0f, 1.0f};
    if (title) {
        title->SetBox(Grid(0xB98), title->box().y);
        title->SetColour(kWhite);
    }
    if (text) {
        text->SetBox(Grid(0xB91), text->box().y);
        text->SetColour(kWhite);
        text->SetWrap(false);
    }
    auto& window = static_cast<Window&>(dark->AddChild(std::make_unique<Window>(*root, title, text)));
    root->AddChild(std::make_unique<Caret>(window));
}

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) { g_view = view; },
    .start = Start,
    .unknown2 = nullptr,
    .stop = [](paf::View* view) {
        view->PageClose(kPage);  // while the window's code is still there
        g_view = nullptr;
    },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
