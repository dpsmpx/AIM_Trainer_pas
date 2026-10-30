#include "core/studio_screen.h"

#include <algorithm>
#include <array>
#include <utility>

#include "core/edit_menu.h"
#include "core/lang.h"
#include "core/scenarios.h"

namespace aim::core {

namespace {

// Ширина подписи без шрифта программы — по знакам.
constexpr int kCharWidth = 7;

}  // namespace

std::string_view studio_button_label(StudioButton b) {
    switch (b) {
        case StudioButton::Start: return tr("Начать");
        case StudioButton::DefaultLayout: return tr("Раскладка по умолчанию");
        case StudioButton::Menu: return tr("В меню");
    }
    return {};
}

int StudioScreen::width_of(std::string_view text) const {
    return measure_ ? measure_(text) : utf8_length(text) * kCharWidth;
}

std::string StudioScreen::tab_title(int tab) const {
    const Scenario* s = studio_.scenario_of(tab);
    return s != nullptr ? scenario_title(*s) : std::string();
}

Rect StudioScreen::dock_area() const {
    return {area_.x1, area_.y1 + kStudioBar + kDockGap, area_.x2, area_.y2};
}

StudioView StudioScreen::view() const {
    StudioView v;
    const int top = area_.y1;
    const int bottom = area_.y1 + kStudioBar;
    // Кнопки — у правого края, по ширине подписи; «В меню» — крайняя.
    std::array<int, kStudioButtons> widths{};
    int buttons = 0;
    for (int i = 0; i < kStudioButtons; ++i) {
        widths.at(static_cast<std::size_t>(i)) =
            width_of(studio_button_label(static_cast<StudioButton>(i))) + 2 * kStudioTabPad;
        buttons += widths.at(static_cast<std::size_t>(i)) + kStudioGap;
    }
    int x = area_.x2 - buttons;
    const int tabs_end = x - kStudioTabPad;
    for (int i = 0; i < kStudioButtons; ++i) {
        const int w = widths.at(static_cast<std::size_t>(i));
        v.buttons.push_back(
            {.button = static_cast<StudioButton>(i), .rect = {x, top + 3, x + w, bottom - 3}});
        x += w + kStudioGap;
    }
    // Вкладки — слева, ярлык по имени; не помещаются — все уже поровну, но
    // не уже «×» с полями; и так не помещаются — видны те, что вокруг
    // выбранной.
    const int count = studio_.tab_count();
    if (count > 0) {
        std::vector<int> w(static_cast<std::size_t>(count));
        int sum = 0;
        for (int t = 0; t < count; ++t) {
            const int label = width_of(tab_title(t)) + 2 * kStudioTabPad + kStudioClose;
            w.at(static_cast<std::size_t>(t)) = std::clamp(label, kStudioTabMin, kStudioTabMax);
            sum += w.at(static_cast<std::size_t>(t)) + kStudioGap;
        }
        const int room = tabs_end - area_.x1 - kStudioGap;
        int first = 0;
        int last = count;
        if (sum > room) {
            const int each = std::max(kStudioTabNarrow, room / count - kStudioGap);
            std::ranges::fill(w, each);
            const int fit = std::max(1, room / (each + kStudioGap));
            if (fit < count) {
                first = std::clamp(studio_.current() - fit / 2, 0, count - fit);
                last = first + fit;
            }
        }
        x = area_.x1 + kStudioGap;
        for (int t = first; t < last; ++t) {
            const int tw = w.at(static_cast<std::size_t>(t));
            const Rect rect{x, top + 3, x + tw, bottom};
            const Rect close{rect.x2 - kStudioClose - 2, rect.y1, rect.x2 - 2, rect.y2};
            v.tabs.push_back({.tab = t, .rect = rect, .close = close});
            x += tw + kStudioGap;
        }
    }
    v.dock_area = dock_area();
    v.dock = dock_.view(v.dock_area, measure());
    return v;
}

Measure StudioScreen::measure() const {
    if (measure_) return measure_;
    return [](std::string_view s) { return utf8_length(s) * kCharWidth; };
}

void StudioScreen::enter() {
    focus_.reset();
    dock_.release();
    code_.reset();
}

std::optional<Rect> StudioScreen::code_content() const {
    const DockView v = dock_.view(dock_area(), measure());
    const auto it = std::ranges::find(v.panes, DockWindow::Code, &DockPane::window);
    if (it == v.panes.end()) return std::nullopt;
    return it->content;
}

bool StudioScreen::wants_text() const {
    return focus_ == DockWindow::Code && studio_.scenario() != nullptr && code_content();
}

void StudioScreen::layout_changed(const DockLayout& before) {
    if (dock_.layout() != before) requests_.emplace_back(SaveDock{.layout = dock_.layout()});
}

StudioAction StudioScreen::click(const ClickInput& click) {
    const Vec2 p = click.position;
    // Окно «Код» — и правой кнопкой: контекстное меню (D-111).
    if (const std::optional<Rect> code = code_content();
        code && code->contains(p) && studio_.scenario() != nullptr) {
        if (focus_ != DockWindow::Code) studio_.break_merge();
        focus_ = DockWindow::Code;
        code_.click(studio_, click, *code, measure());
        return StudioAction::None;
    }
    if (click.button != MouseButton::Left) return StudioAction::None;
    const StudioView v = view();
    for (const StudioTabView& t : v.tabs) {
        if (!t.rect.contains(p)) continue;
        if (t.close.contains(p))
            studio_.close(t.tab);
        else
            studio_.select(t.tab);
        // Другой код — с начала.
        code_.reset();
        return StudioAction::None;
    }
    for (const StudioButtonView& b : v.buttons) {
        if (!b.rect.contains(p)) continue;
        switch (b.button) {
            case StudioButton::Start:
                if (studio_.scenario() == nullptr) return StudioAction::None;
                // Реплеи рекорда прежних наборов — до замера (D-95).
                studio_.settle();
                return StudioAction::Start;
            case StudioButton::DefaultLayout: {
                const DockLayout before = dock_.layout();
                dock_.reset();
                layout_changed(before);
                return StudioAction::None;
            }
            case StudioButton::Menu: studio_.settle(); return StudioAction::Close;
        }
    }
    const DockLayout before = dock_.layout();
    const DockHit hit = dock_.press(p, v.dock_area, measure());
    switch (hit.kind) {
        case DockHit::Kind::Pane:
        case DockHit::Kind::Label:
            // Другое окно — правка в нём отдельная (core/studio.h).
            if (focus_ != hit.window) studio_.break_merge();
            focus_ = hit.window;
            break;
        case DockHit::Kind::Collapse:
            if (focus_ == hit.window) focus_.reset();
            break;
        case DockHit::Kind::Splitter: pressed_ = before; return StudioAction::None;
        case DockHit::Kind::None: break;
    }
    layout_changed(before);
    return StudioAction::None;
}

void StudioScreen::drag(Vec2 cursor, bool left_held) {
    cursor_ = cursor;
    if (code_.selecting()) {
        if (const std::optional<Rect> code = code_content())
            code_.drag(studio_, cursor, left_held, *code, measure());
        return;
    }
    if (!dock_.dragging()) return;
    if (left_held) {
        dock_.drag(cursor);
        return;
    }
    dock_.release();
    layout_changed(pressed_);
}

StudioAction StudioScreen::key(const KeyInput& key) {
    // Окно «Код» с фокусом — его клавиши; Esc без подсказок и меню — экрану.
    if (wants_text()) {
        if (const std::optional<Rect> code = code_content();
            code && code_.key(studio_, key, *code, measure()))
            return StudioAction::None;
    }
    switch (key.key) {
        case Key::Escape: studio_.settle(); return StudioAction::Close;
        case Key::Shortcut:
            // Вне окна «Код» — отмена и повтор вкладки (D-110).
            if (const std::optional<EditCommand> c = edit_shortcut(key.letter, key.shift)) {
                if (*c == EditCommand::Undo) studio_.undo();
                if (*c == EditCommand::Redo) studio_.redo();
            }
            return StudioAction::None;
        case Key::Space:
        case Key::R:
        case Key::M:
        case Key::Up:
        case Key::Down:
        case Key::PageUp:
        case Key::PageDown:
        case Key::Enter:
        case Key::Backspace:
        case Key::Left:
        case Key::Right:
        case Key::Home:
        case Key::End:
        case Key::Delete:
        case Key::Tab: return StudioAction::None;
    }
    return StudioAction::None;
}

void StudioScreen::text(const TextInput& text) {
    if (!wants_text()) return;
    if (const std::optional<Rect> code = code_content())
        code_.text(studio_, text, *code, measure());
}

void StudioScreen::wheel(const WheelInput& wheel) {
    if (const std::optional<Rect> code = code_content();
        code && code->contains(cursor_) && studio_.scenario() != nullptr)
        code_.wheel(studio_, wheel, *code, measure());
}

std::vector<StudioScreenRequest> StudioScreen::take_requests() {
    std::vector<StudioScreenRequest> out;
    for (StudioRequest& r : studio_.take_requests())
        std::visit([&](auto& request) { out.emplace_back(std::move(request)); }, r);
    for (StudioScreenRequest& r : requests_)
        out.push_back(std::move(r));
    requests_.clear();
    return out;
}

}  // namespace aim::core
