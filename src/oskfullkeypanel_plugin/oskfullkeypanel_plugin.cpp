// oskfullkeypanel_plugin.sprx: the on-screen keyboard with a key for every letter.
// docs/research/osk.md.
#include "basic_plugins/interface.h"
#include "osk_plugin/interface.h"
#include "oskfullkeypanel_plugin/key_map.h"
#include "paf/controls.h"
#include "paf/custom_render.h"
#include "paf/export.h"
#include "paf/log.h"
#include "paf/module.h"
#include "paf/text.h"
#include "paf/view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using basic_plugins::PlaySound;
using osk::Layout;
using paf::Keycode;
using paf::Vec3;
using Colour = std::array<float, 4>;

constexpr const char* kPage = "fullkey_panel";
constexpr const char* kRoot = "fullkey_osk_init_point";

// 0x1BD00: it rises into place, and sinks and fades when it closes.
constexpr float kOpenMs = 150.0f, kCloseMs = 150.0f, kClosedMs = 130.0f;
constexpr Vec3 kSunk{0.0f, -10.0f, 0.0f};
constexpr float kPopupMs = 150.0f;
constexpr float kRestingAlpha = 0.5f;  // of the keys without the focus, 0x420F8
constexpr float kIdleAlpha = 0.4f;     // 0x2182C, while a real keyboard is in use
constexpr float kNothingToPaste = 0.2f;
constexpr float kHelpMs = 1000.0f;     // 0x2C2EC
constexpr float kPulseMs = 600.0f;     // of the focus, one way

// Layout ids. Columns are 0xC33 to 0xC3C, the size of the whole is 0xC07 and 0xC08.
constexpr std::uint32_t kLeftEdge = 0xC0B, kTopEdge = 0xC15, kWidth = 0xC07, kHeight = 0xC08;
constexpr std::uint32_t kFirstColumn = 0xC33, kKeyWidth = 0xC51, kWideWidth = 0xC50,
                        kKeyHeight = 0xC52;
constexpr std::array<std::uint32_t, 7> kRowIds{0xC3E, 0xC45, 0xC46, 0xC47, 0, 0xC43, 0xC44};
constexpr float kGap = 10.0f;  // below the edit box

constexpr const char* kFrame[] = {
    "oskpanel_base1x0", "oskpanel_base1x1", "oskpanel_base1x2", "oskpanel_base2x0",
    "oskpanel_base2x1", "oskpanel_base2x2", "oskpanel_base2x3", "oskpanel_base3x0",
    "oskpanel_base3x1", "oskpanel_base3x2"};

constexpr Colour kWhite{1.0f, 1.0f, 1.0f, 1.0f};
constexpr Colour kLetter{0.0f, 0.0f, 0.0f, 0.8f};
constexpr Colour kGrey{0.224f, 0.224f, 0.224f, 1.0f}, kBlue{0.008f, 0.2f, 0.365f, 1.0f},
    kGreen{0.056f, 0.216f, 0.216f, 1.0f};
constexpr Colour kPrediction{0.79f, 0.92f, 0.97f, 1.0f};
constexpr float kPredictionSize = 16.0f;
constexpr Colour kChosenSymbol{0.2f, 0.2f, 0.2f, 1.0f};

// The function keys: 0x114E0.
struct FunctionKey {
    int row, column;
    bool wide;
    const char* base;
    const char* icon;    // null for a blank key
    const char* button;  // the pad's button for it, or null
    Colour tint;
};
constexpr FunctionKey kFunctionKeys[] = {
    {5, 0, false, "BUTTON_BASE_O", "MODE_SYMBOL", nullptr, kGrey},
    {5, 1, false, "BUTTON_BASE_E", nullptr, nullptr, kGrey},
    {5, 2, false, "BUTTON_BASE_E", "FUNCTION_a_ac", "LABEL_L2", kGrey},
    {5, 3, false, "BUTTON_BASE_E", "FUNCTION_SUBPANEL", "LABEL_R2", kGrey},
    {5, 4, true, "BUTTON_BASE_B", "EN_LABEL_DELETE", "LABEL_SQUARE", kBlue},
    {5, 6, true, "BUTTON_BASE_B", "EN_LABEL_SPACE", "LABEL_TRIANGLE", kBlue},
    {5, 8, true, "BUTTON_BASE_B", "EN_LABEL_RETURN", nullptr, kBlue},
    {6, 0, false, "BUTTON_BASE_B_S", "LABEL_UP", nullptr, kBlue},
    {6, 1, false, "BUTTON_BASE_B_S", "LABEL_DOWN", nullptr, kBlue},
    {6, 2, false, "BUTTON_BASE_B_S", "LABEL_LEFT", "LABEL_L1", kBlue},
    {6, 3, false, "BUTTON_BASE_B_S", "LABEL_RIGHT", "LABEL_R1", kBlue},
    {6, 4, false, "BUTTON_BASE_P", "MODE_10KEY", nullptr, kGreen},
    {6, 5, false, "BUTTON_BASE_P", nullptr, nullptr, kGrey},
    {6, 6, true, "BUTTON_BASE_G", "EN_LABEL_MODE", "LABEL_SELECT", kGreen},
    {6, 8, true, "BUTTON_BASE_G", "EN_LABEL_CLOSE", "LABEL_START", kGreen},
    {6, 10, false, "BUTTON_BASE_B", "KEYTOP_COPY", nullptr, kBlue},
    {6, 11, false, "BUTTON_BASE_B", "KEYTOP_PASTE", nullptr, kBlue},
};

// What the language of the system allows, in the order of the select button.
struct InputMode {
    Layout layout;
    const char* name;
};
constexpr InputMode kInputModes[] = {{Layout::English, "msg_console_lang_english"},
                                     {Layout::Abc, "msg_abc_accent"},
                                     {Layout::Numbers, "msg_123"},
                                     {Layout::Url, "msg_url"}};

paf::View* g_view = nullptr;
std::u16string g_copied;  // between two edits

float Grid(std::uint32_t id) { return paf::LayoutTable::Current().Grid(id); }

struct Place {
    float x, y, width, height;  // from the top left corner
};

Place KeyPlace(int key) {
    if (key == osk::kCopy) return {Grid(0xC4E), Grid(0xC4F), Grid(0xAA2), Grid(0xAA3)};
    if (key == osk::kPaste) return {Grid(0xC4C), Grid(0xC4D), Grid(0xA99), Grid(0xA9A)};
    int row = key / 10, column = key % 10;
    bool wide = false;
    if (key >= osk::kCharacterKeys) {
        const FunctionKey& function = kFunctionKeys[key - osk::kCharacterKeys];
        row = function.row;
        column = function.column;
        wide = function.wide;
    }
    return {Grid(kFirstColumn + static_cast<std::uint32_t>(column)),
            Grid(kRowIds[static_cast<std::size_t>(row)]), Grid(wide ? kWideWidth : kKeyWidth),
            Grid(kKeyHeight)};
}

void DrawTexture(paf::DrawContext& context, const char* name, const Vec3& from, const Place& place,
                 const Colour& colour = kWhite, const paf::Parts& parts = {}) {
    const auto texture = g_view->Texture(name);
    if (!texture || place.width <= 0.0f || colour[3] * context.alpha < paf::kMinAlpha) return;
    const float height = std::abs(place.height);
    const Vec3 centre{from.x + place.x + place.width * 0.5f, from.y + place.y - height * 0.5f,
                      from.z};
    const Vec3 size{place.width, height, 0.0f};
    if (parts.x || parts.y) {
        paf::DrawParts(context, texture->id, texture->size, parts, centre, size, colour);
    } else if (place.height < 0.0f) {  // upside down
        paf::DrawSprite(context, texture->id, centre, size, colour, {0.0f, 1.0f, 1.0f, -1.0f});
    } else {
        paf::DrawSprite(context, texture->id, centre, size, colour);
    }
}

std::unique_ptr<paf::PhText> MakeText(float size, std::uint16_t anchor, const Colour& colour) {
    auto text = std::make_unique<paf::PhText>("fullkey_text");
    text->SetSize(size);
    text->SetAnchor(anchor);
    text->SetColour(colour);
    return text;
}

// The menu of the Input Mode key. 0x277B4.
class ModeMenu {
public:
    explicit ModeMenu(Layout current) {
        const float size = Grid(0xCC2), pitch = size + kSpacing;
        for (const InputMode& mode : kInputModes) {
            if (mode.layout == current) row_ = rows_.size();
            auto row = std::make_unique<paf::PhButton>(mode.name);
            row->SetText(g_view->GetString(mode.name).value_or(u""));
            row->SetPosition({kX + Grid(kMenuWidth) * 0.5f,
                              kTextY - size * 0.5f - pitch * static_cast<float>(rows_.size()),
                              0.0f});
            rows_.push_back(std::move(row));
        }
        alpha_.MoveTo(1.0f, kPopupMs, paf::FrameClock::Current(), paf::Curve::Linear);
    }

    std::size_t row() const { return row_; }
    void Move(int by, bool held) {
        const std::size_t count = rows_.size();
        const std::size_t next = by < 0 ? row_ + count - 1 : row_ + 1;
        if (held && (by < 0 ? row_ == 0 : next == count)) return;
        row_ = next % count;
        PlaySound("snd_cursor");
    }
    void Close() {
        closing_ = true;
        alpha_.MoveTo(0.0f, kPopupMs, paf::FrameClock::Current(), paf::Curve::Linear);
    }
    bool closing() const { return closing_; }
    bool gone() const { return closing_ && alpha_.value() <= 0.0f; }

    void Update(const paf::FrameClock& clock) {
        alpha_.Update(clock);
        for (std::size_t i = 0; i < rows_.size(); ++i) {
            rows_[i]->SetLit(i == row_);
            rows_[i]->Update(clock);
        }
    }

    void Draw(paf::DrawContext& context, const Vec3& from) const {
        const float above = std::exchange(context.alpha, context.alpha * alpha_.value());
        const float width = Grid(kMenuWidth);
        const float height = Grid(kRowHeight) * static_cast<float>(rows_.size() + 1);
        const float left = Grid(0xCB6), right = Grid(0xCB8), top = Grid(0xCB7),
                    bottom = Grid(0xCB9);
        const float x[] = {0.0f, left, width - right}, w[] = {left, width - left - right, right};
        const float y[] = {0.0f, top, height - bottom}, h[] = {top, height - top - bottom, bottom};
        constexpr const char* kNames[3][3] = {
            {"MENU_BASE_0x0", "MENU_BASE_0x1", "MENU_BASE_0x2"},
            {"MENU_BASE_1x0", "MENU_BASE_1x1", "MENU_BASE_1x2"},
            {"MENU_BASE_2x0", "MENU_BASE_2x1", "MENU_BASE_2x2"}};
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                DrawTexture(context, kNames[i][j], from, {kX + x[i], kTop - y[j], w[i], h[j]});
            }
        }
        for (const auto& row : rows_) row->DrawAt(context, from);
        context.alpha = above;
    }

private:
    static constexpr std::uint32_t kMenuWidth = 0xCB4, kRowHeight = 0xCBD;
    static constexpr float kX = 432.0f, kTop = -118.0f, kTextY = -134.0f, kSpacing = 8.9f;

    std::vector<std::unique_ptr<paf::PhButton>> rows_;
    std::size_t row_ = 0;
    paf::AnimatedValue alpha_{0.0f};
    bool closing_ = false;
};

// 0x392A0.
class SymbolPalette {
public:
    explicit SymbolPalette(Layout layout)
        : symbols_(osk::Symbols(layout)), focus_(static_cast<int>(symbols_.size())) {
        for (int i = 0; i < osk::kSymbolColumns * osk::kSymbolRows; ++i) {
            cells_.push_back(MakeText(Grid(0x14), paf::anchor::Centre, kWhite));
        }
        Fill();
    }

    char16_t current() const { return symbols_[static_cast<std::size_t>(focus_.current())]; }
    void Move(Keycode direction, bool held) {
        if (!focus_.Move(direction, held)) return;
        Fill();
        PlaySound("snd_cursor");
    }

    void Draw(paf::DrawContext& context, const Vec3& panel) const {
        const Vec3 from{panel.x + Grid(0xB86), panel.y + Grid(0xBCB), panel.z};
        const float x = Grid(0xB83), y = Grid(0xB82), step = Grid(0xCCA), size = Grid(0xB7C);
        const float across = osk::kSymbolColumns * step, down = osk::kSymbolRows * step;
        DrawTexture(context, "BASE_SYMBOL", from,
                    {0.0f, 0.0f, across + Grid(0xB84), down + Grid(0xB85)}, kWhite,
                    {.x = true, .y = true});
        const int row = focus_.cell() / osk::kSymbolColumns;
        const int column = focus_.cell() % osk::kSymbolColumns;
        DrawTexture(context, "FOCUS_SYMBOL", from,
                    {x + step * static_cast<float>(column), y - step * static_cast<float>(row),
                     size, size});
        for (std::size_t i = 0; i < cells_.size(); ++i) {
            const auto cell = static_cast<int>(i);
            const float right = static_cast<float>(cell % osk::kSymbolColumns) + 0.5f;
            const float below = static_cast<float>(cell / osk::kSymbolColumns) + 0.5f;
            cells_[i]->DrawAt(context, {from.x + x + step * right, from.y + y - step * below, from.z});
        }
        if (focus_.rows() <= osk::kSymbolRows) return;
        const Place track{across + Grid(0xB80), y, Grid(0xB81), down};
        const float share = down / static_cast<float>(focus_.rows());
        DrawTexture(context, "SCROLL_BASE_SYMBOL", from, track, kWhite, {.y = true});
        DrawTexture(context, "SCROLL_KNOB_SYMBOL", from,
                    {track.x, y - share * static_cast<float>(focus_.first()), track.width,
                     share * osk::kSymbolRows},
                    kWhite, {.y = true});
        const float width = Grid(0xFB0), height = Grid(0xFB1);
        const float left = x + across * 0.5f - width * 0.5f;
        if (focus_.first() > 0) {
            DrawTexture(context, "LIST_WINDOW_GUIDE", from,
                        {left, y + step + height * 0.5f, width, height});
        }
        if (focus_.first() + osk::kSymbolRows < focus_.rows()) {
            DrawTexture(context, "LIST_WINDOW_GUIDE", from,
                        {left, y - down - step + height * 0.5f, width, -height});
        }
    }

private:
    void Fill() {
        for (std::size_t i = 0; i < cells_.size(); ++i) {
            const std::size_t at = static_cast<std::size_t>(focus_.first() * osk::kSymbolColumns) + i;
            cells_[i]->SetColour(static_cast<int>(i) == focus_.cell() ? kChosenSymbol : kWhite);
            cells_[i]->SetText(at < symbols_.size() ? std::u16string(1, symbols_[at]) : u"");
        }
    }

    std::u16string_view symbols_;
    osk::SymbolFocus focus_;
    std::vector<std::unique_ptr<paf::PhText>> cells_;
};

// Everything on the panel that is not a plain image of the page.
class Keyboard final : public paf::PhWidget, public paf::PhEditBox::Panel {
public:
    Keyboard(paf::PhPlane& root) : PhWidget("fullkey_keyboard"), root_(root) {
        for (int i = 0; i < 40; ++i) {
            letters_.push_back(
                MakeText(0.0f, paf::anchor::Right | paf::anchor::Bottom, kLetter));
        }
        help_ = MakeText(Grid(0x14), paf::anchor::Left | paf::anchor::Top, kWhite);
        help_->SetPosition({Grid(0xB55), Grid(0xB56), 0.0f});
        help_->SetText(g_view->GetString("msg_help_dell_all_osk").value_or(u""));
        Open();
        paf::PhEditBox::SetPanel(this);
    }
    ~Keyboard() override { paf::PhEditBox::SetPanel(nullptr); }

    void OnButton(const paf::KeyEvent& event) override {
        if (event.code == Keycode::Square || event.code == Keycode::L1) NoteHeld(event);
        if (!event.pressed || closing_ || !box()) return;
        active_ = true;
        const bool held = event.repeat;
        if (menu_ && !menu_->closing()) return OnMenuButton(event.code, held);
        if (palette_) return OnPaletteButton(event.code, held);
        switch (event.code) {
            case Keycode::Up:
            case Keycode::Down:
            case Keycode::Left:
            case Keycode::Right:
                if (focus_.Move(event.code, layout(), held)) PlaySound("snd_cursor");
                return;
            case Keycode::Decide: return Push(focus_.key(), held);
            case Keycode::Cancel:
                if (held) return;
                PlaySound("snd_cancel");
                return box()->EndEdit(false);
            case Keycode::ContextMenu: return Push(osk::kSpace, held);
            case Keycode::Square: return Push(osk::kDelete, held);
            case Keycode::L1:
                if (square_held_) return DeleteAll();
                return Push(osk::kLeft, held);
            case Keycode::R1: return Push(osk::kRight, held);
            case Keycode::L2: return Push(osk::kAccent, held);
            case Keycode::R2: return Push(osk::kShift, held);
            case Keycode::Start: return Push(osk::kEnter, held);
            case Keycode::Select:
                if (held) return;
                SetInputMode((mode_ + 1) % std::size(kInputModes));
                return PlaySound("snd_decide");
            default: return;
        }
    }

    // On a real keyboard. The keys dim, as with a USB keyboard on the console, until a
    // button is pressed. Enter pushes the key with the focus only before that.
    bool OnCharacter(char16_t character) override {
        if (closing_ || !box()) return false;
        if (character == 13 && (active_ || menu_ || palette_)) {
            OnButton({Keycode::Decide, true, false});
            return true;
        }
        if (character == 27 && (menu_ || palette_)) {
            OnButton({Keycode::Cancel, true, false});
            return true;
        }
        palette_.reset();
        if (menu_) menu_->Close();
        active_ = false;
        return false;
    }

    void Update(const paf::FrameClock& clock) override {
        const float ms = clock.GetFrameTime() * 1000.0f;
        pulse_ms_ = std::fmod(pulse_ms_ + ms, 2.0f * kPulseMs);
        if (square_held_) square_ms_ += ms;
        if (menu_) {
            menu_->Update(clock);
            if (menu_->gone()) menu_.reset();
        }
        if (!closing_ && !box()) Close();
        if (!closing_) return;
        closed_ms_ += ms;
        if (closed_ms_ < kClosedMs) return;
        if (box()) {
            Open();
        } else if (!unloading_) {
            unloading_ = true;
            paf::View::Unload(g_view->name());
        }
    }

    void DrawAt(paf::DrawContext& context, const Vec3& at) const override {
        const float above = std::exchange(context.alpha, context.alpha * (active_ ? 1.0f : kIdleAlpha));
        for (int key = 0; key < osk::kKeys; ++key) {
            if (key < 40 || key >= osk::kCharacterKeys) DrawKey(context, at, key);
        }
        context.alpha = above;
        if (const char* const guide = Guide()) {
            DrawTexture(context, guide, at, {Grid(0xC8D), Grid(0xC8E), Grid(0xC8F), Grid(0xC90)});
            DrawTexture(context, "MODE_GUIDE_NM_H", at,
                        {Grid(0xC91), Grid(0xC92), Grid(0xC93), Grid(0xC94)});
        }
        if (square_held_ && square_ms_ > kHelpMs && !palette_ && !menu_) help_->DrawAt(context, at);
        if (menu_) menu_->Draw(context, at);
        if (palette_) palette_->Draw(context, at);
    }

private:
    // The box that is typed in. Another one may follow while the panel closes.
    paf::PhEditBox* box() const { return paf::PhEditBox::Editing(); }

    Layout layout() const { return accent_ ? Layout::Accent : kInputModes[mode_].layout; }
    bool HasAccents() const {
        const Layout base = kInputModes[mode_].layout;
        return base == Layout::English || base == Layout::Abc;
    }
    bool HasShift() const { return kInputModes[mode_].layout != Layout::Numbers; }

    void Open() {
        closing_ = false;
        closed_ms_ = 0.0f;
        active_ = true;
        square_held_ = false;
        focus_ = {};
        SetInputMode(0);
        const paf::FrameClock& clock = paf::FrameClock::Current();
        root_.alpha.Set(1.0f);
        root_.offset.Set(kSunk);
        root_.offset.MoveTo({}, kOpenMs, clock, paf::Curve::SquareRoot);
        if (!box()) return;
        // Below the box and within the screen: 0x377BD4 and 0x2FD8C.
        Vec3 corner = box()->corner();
        const float width = Grid(kWidth), height = Grid(kHeight);
        corner.x = std::clamp(corner.x, -960.0f, 960.0f - width);
        corner.y = std::max(corner.y - box()->height() - kGap, -540.0f + height);
        const bool in_window = !box()->title().empty();
        if (in_window) corner = osk_plugin::PanelCorner();
        const auto [x, y, z] = corner;
        // The window has its own frame, which is there in place of this one.
        for (const char* const name : kFrame) {
            if (paf::PhWidget* const part = g_view->FindWidget(name)) {
                part->FadeTo(in_window ? 0.0f : 1.0f, 0.0f, clock, paf::Curve::Linear);
            }
        }
        if (paf::PhWidget* const mode = g_view->FindWidget("fullkey_mode_text")) {
            auto& text = dynamic_cast<paf::PhText&>(*mode);
            text.SetSize(kPredictionSize);
            text.SetColour(kPrediction);
            text.SetText(g_view->GetString("msg_prediction").value_or(u""));
        }
        root_.SetPosition({x - std::floor(Grid(kLeftEdge) + 0.5f),
                           y - std::floor(Grid(kTopEdge) + 0.5f), 0.0f});
    }

    void Close() {
        closing_ = true;
        closed_ms_ = 0.0f;
        menu_.reset();
        palette_.reset();
        const paf::FrameClock& clock = paf::FrameClock::Current();
        root_.offset.MoveTo(kSunk, kCloseMs, clock, paf::Curve::SquareRoot);
        root_.FadeTo(0.0f, kCloseMs, clock, paf::Curve::Linear);
    }

    void SetInputMode(std::size_t mode) {
        mode_ = mode;
        accent_ = shift_ = false;
        ShowLetters();
    }

    // 0xD9C4. The letters stand at the right of their keys.
    void ShowLetters() {
        const float width = Grid(kKeyWidth), height = Grid(kKeyHeight);
        for (int key = 0; key < 40; ++key) {
            const char16_t character = osk::Character(layout(), shift_, key);
            paf::PhText& letter = *letters_[static_cast<std::size_t>(key)];
            const bool small = character == u',' || character == u'.';
            letter.SetText(u"");
            letter.SetSize(small ? 28.0f : 24.0f);
            letter.SetBox(width, height);
            letter.SetPosition({65.0f, small ? -65.4f : -74.0f, 0.0f});
            if (character != 0) letter.SetText(std::u16string(1, character));
        }
        focus_.Check(layout());
    }

    const char* Guide() const {
        if (!HasAccents()) return nullptr;
        if (accent_) return shift_ ? "MODE_GUIDE_ALPHABET_ACCENT_CAP" : "MODE_GUIDE_ALPHABET_ACCENT";
        return shift_ ? "MODE_GUIDE_ALPHABET_CAP" : "MODE_GUIDE_ALPHABET";
    }

    void NoteHeld(const paf::KeyEvent& event) {
        if (event.code != Keycode::Square) return;
        if (!event.pressed || !event.repeat) square_ms_ = 0.0f;
        square_held_ = event.pressed;
    }

    void DeleteAll() {
        if (box()->DeleteAll()) PlaySound("snd_cancel");
    }

    // 0x317C8, from the cross button on.
    void Push(int key, bool held) {
        if (key < osk::kCharacterKeys) {
            const char16_t character = osk::Character(layout(), shift_, key);
            if (!held && character != 0 && box()->Insert(character)) PlaySound("snd_decide");
            return;
        }
        switch (key) {
            case osk::kDelete:
                box()->Backspace();
                return PlaySound("snd_cancel");
            case osk::kLeft:
            case osk::kRight:
                box()->MoveCaret(key == osk::kLeft ? -1 : 1);
                return PlaySound("snd_cursor");
            case osk::kSpace:
                box()->Insert(u' ');
                return PlaySound("snd_decide");
            default: break;
        }
        if (held) return;
        switch (key) {
            case osk::kSymbols:
                if (layout() == Layout::Numbers) return;
                palette_ = std::make_unique<SymbolPalette>(layout());
                return;
            case osk::kAccent:
                if (!HasAccents()) return;
                accent_ = !accent_;
                break;
            case osk::kShift:
                if (!HasShift()) return;
                shift_ = !shift_;
                break;
            case osk::kInputMode: menu_ = std::make_unique<ModeMenu>(kInputModes[mode_].layout); break;
            case osk::kEnter: {
                PlaySound("snd_decide");
                // It may delete the box.
                return box()->EndEdit(true);
            }
            case osk::kCopy:
                if (box()->hidden() || box()->text().empty()) return;
                g_copied = box()->text();
                break;
            case osk::kPaste:
                if (g_copied.empty()) return;
                for (const char16_t character : g_copied) box()->Insert(character);
                break;
            // Up, down and Return are for boxes with several lines, which do not exist
            // yet, and neither does the keypad of a phone.
            default: return;
        }
        ShowLetters();
        PlaySound("snd_decide");
    }

    void OnMenuButton(Keycode code, bool held) {
        if (code == Keycode::Up || code == Keycode::Down) {
            return menu_->Move(code == Keycode::Up ? -1 : 1, held);
        }
        if (held) return;
        if (code == Keycode::Decide) {
            SetInputMode(menu_->row());
            PlaySound("snd_decide");
        } else if (code == Keycode::Cancel) {
            PlaySound("snd_cancel");
        } else {
            return;
        }
        menu_->Close();
    }

    // 0x39114.
    void OnPaletteButton(Keycode code, bool held) {
        if (code >= Keycode::Up && code <= Keycode::Right) return palette_->Move(code, held);
        if (held) return;
        if (code == Keycode::Decide || code == Keycode::ContextMenu) {
            if (box()->Insert(palette_->current())) PlaySound("snd_decide");
            if (code == Keycode::ContextMenu) return;
        } else {
            PlaySound("snd_cancel");
        }
        palette_.reset();
    }

    void DrawKey(paf::DrawContext& context, const Vec3& at, int key) const {
        const Place place = KeyPlace(key);
        const FunctionKey* const function =
            key >= osk::kCharacterKeys ? &kFunctionKeys[key - osk::kCharacterKeys] : nullptr;
        const bool focused =
            key == focus_.key() && active_ && !palette_ && !(menu_ && !menu_->closing());
        DrawTexture(context, function ? function->base : "BUTTON_BASE_WHITE", at, place,
                    {1.0f, 1.0f, 1.0f, focused ? 1.0f : kRestingAlpha});
        const Vec3 corner{at.x + place.x, at.y + place.y, at.z};
        if (focused) {
            DrawFocus(context, corner, key, function && function->wide);
        }
        if (!function) {
            letters_[static_cast<std::size_t>(key)]->DrawAt(context, corner);
            return;
        }
        // A line break needs a box with several lines (0x185A0), which there is none of yet.
        const bool missing = key == osk::kReturn || (key == osk::kAccent && !HasAccents()) ||
                             (key == osk::kShift && !HasShift());
        Colour tint = function->tint;
        if (key == osk::kPaste && g_copied.empty()) tint[3] = kNothingToPaste;
        if (function->button && !missing) {
            DrawTexture(context, function->button, corner, {0.0f, 0.0f, 74.0f, 28.0f});
        }
        if (function->icon && !missing) {
            const float width = function->wide ? 140.0f : 72.0f;
            const float height = function->wide ? 44.0f : 54.0f;
            DrawTexture(context, function->icon, corner,
                        {place.width - width, height - 54.0f, width, height}, tint);
        }
    }

    // 0x1D320.
    void DrawFocus(paf::DrawContext& context, const Vec3& corner, int key, bool wide) const {
        const float pulse =
            pulse_ms_ > kPulseMs ? 2.0f - pulse_ms_ / kPulseMs : pulse_ms_ / kPulseMs;
        const bool copy = key == osk::kCopy || key == osk::kPaste;
        const Place place = wide   ? Place{-10.0f, 3.0f, 165.0f, 66.0f}
                            : copy ? Place{-8.0f, 3.0f, 119.0f, 65.0f}
                                   : Place{-5.0f, 5.0f, 80.0f, 68.0f};
        DrawTexture(context, wide || copy ? "LBTN_FOCUS" : "SBTN_FOCUS", corner, place,
                    {1.0f, 1.0f, 1.0f, pulse});
    }

    paf::PhPlane& root_;
    std::vector<std::unique_ptr<paf::PhText>> letters_;
    std::unique_ptr<paf::PhText> help_;
    std::unique_ptr<ModeMenu> menu_;
    std::unique_ptr<SymbolPalette> palette_;
    osk::KeyFocus focus_;
    std::size_t mode_ = 0;
    bool accent_ = false, shift_ = false;
    bool active_ = true;  // main +0xA60: the pad is in use, not a real keyboard
    bool square_held_ = false;
    float square_ms_ = 0.0f, pulse_ms_ = 0.0f;
    bool closing_ = false, unloading_ = false;
    float closed_ms_ = 0.0f;
};

// Parts of the page for other layouts, or drawn by the keyboard.
constexpr const char* kUnused[] = {
    "fullkey_osk_panel_base", "fullkey_list_base", "fullkey_candidate_list_base0x0",
    "fullkey_candidate_list_base0x1", "fullkey_candidate_list_base0x2",
    "fullkey_candidate_list_base1x0", "fullkey_candidate_list_base1x1",
    "fullkey_candidate_list_base1x2", "fullkey_candidate_list_base2x0",
    "fullkey_candidate_list_base2x1", "fullkey_candidate_list_base2x2",
    "fullkey_button_list_focus", "fullkey_button_list_focus_offset",
    "fullkey_button_input_mode_kb", "fullkey_button_input_mode_left",
    "fullkey_button_input_mode_right", "fullkey_button_input_mode_center",
    "fullkey_scroll_knob", "fullkey_list_window_focus", "fullkey_list_gem_guide_top",
    "fullkey_list_gem_guide_bottom", "fullkey_list_text", "fullkey_list_text_focus",
    "fullkey_guide_text"};

paf::ViewCallbacks g_callbacks{
    .init = [](paf::View* view) { g_view = view; },
    .start = [](paf::View* view) {
        view->PageOpen(kPage);
        auto* const root = dynamic_cast<paf::PhPlane*>(view->FindWidget(kRoot));
        if (!root) return paf::View::Unload(view->name());
        const paf::FrameClock& clock = paf::FrameClock::Current();
        for (const char* const name : kUnused) {
            if (paf::PhWidget* const part = view->FindWidget(name)) {
                part->FadeTo(0.0f, 0.0f, clock, paf::Curve::Linear);
            }
        }
        root->AddChild(std::make_unique<Keyboard>(*root));
    },
    .unknown2 = nullptr,
    .stop = [](paf::View* view) {
        view->PageClose(kPage);  // while the keyboard's code is still there
        g_view = nullptr;
    },
};

}  // namespace

PRX_EXPORT int module_start(std::size_t, void* argp) {
    (*static_cast<paf::Module**>(argp))->SetInterface(1, &g_callbacks);
    return 0;
}

PRX_EXPORT int module_stop() { return 0; }
