#include "core/code_window.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>

#include "core/lang.h"

namespace aim::core {

namespace {

constexpr std::array<CodeButton, kCodeButtons> kButtons{CodeButton::Stage,     CodeButton::Variant,
                                                        CodeButton::Condition, CodeButton::Ramp,
                                                        CodeButton::Format,    CodeButton::Syntax};
constexpr int kCodeButtonGap = 3;
// Повторный щелчок — не дальше стольких px от прошлого.
constexpr double kClickSlop = 4.0;

bool lead_byte(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U;
}

// Начала знаков строки и её конец: начало столбца i — starts[i].
std::vector<std::size_t> column_starts(std::string_view line) {
    std::vector<std::size_t> starts;
    for (std::size_t i = 0; i < line.size(); ++i)
        if (lead_byte(line[i])) starts.push_back(i);
    starts.push_back(line.size());
    return starts;
}

// Набранный знак открывает подсказки: буква, цифра, кавычка, «_» или
// знак не латиницы.
bool opens_hints(std::string_view typed) {
    if (typed.empty()) return false;
    const auto c = static_cast<unsigned char>(typed.back());
    return std::isalnum(c) != 0 || c == '"' || c == '_' || c >= 0x80;
}

}  // namespace

std::string_view code_button_label(CodeButton b) {
    switch (b) {
        case CodeButton::Stage: return tr("+ этап");
        case CodeButton::Variant: return tr("+ вариант");
        case CodeButton::Condition: return tr("+ условие");
        case CodeButton::Ramp: return tr("+ усложнять");
        case CodeButton::Format: return tr("Форматировать");
        case CodeButton::Syntax: return tr("Синтаксис для ИИ");
    }
    return {};
}

std::vector<CodeRun> code_runs(std::string_view line, int first, int count) {
    std::vector<CodeRun> runs;
    if (count <= 0) return runs;
    const std::vector<std::size_t> starts = column_starts(line);
    const int columns = static_cast<int>(starts.size()) - 1;
    // Столбец байта at — сколько знаков начинается до него.
    const auto column_of = [&](std::size_t at) {
        return static_cast<int>(std::ranges::lower_bound(starts, at) - starts.begin());
    };
    const int last = std::min(first + count, columns);
    for (const CodeSpan& span : highlight_line(line)) {
        const int from = std::max(column_of(span.begin), first);
        const int to = std::min(column_of(span.end), last);
        if (from >= to) continue;
        const std::size_t b1 = starts.at(static_cast<std::size_t>(from));
        const std::size_t b2 = starts.at(static_cast<std::size_t>(to));
        runs.push_back(
            {.column = from, .text = std::string(line.substr(b1, b2 - b1)), .token = span.token});
    }
    return runs;
}

// ---- Место ----

CodeLayout CodeWindow::layout(const Rect& content, const Studio& studio,
                              const Measure& measure) const {
    CodeLayout l;
    const int lh = std::max(1, metrics_.line_height);
    const double cw = std::max(1.0, metrics_.char_width);
    // Кнопки — слева направо; не помещаются — дальше их нет.
    int x = content.x1 + kCodeButtonGap;
    for (const CodeButton b : kButtons) {
        const int w = measure(code_button_label(b)) + 2 * kCodePad;
        if (x + w > content.x2 - kCodeButtonGap) break;
        l.buttons.emplace_back(b, Rect{x, content.y1 + 3, x + w, content.y1 + kCodeBar - 3});
        x += w + kCodeButtonGap;
    }
    const bool error = studio.code_error().has_value();
    const int top = std::min(content.y1 + kCodeBar, content.y2);
    const int bottom = std::max(top, content.y2 - (error ? lh + kCodePad : 0));
    // Номера строк — не меньше двух цифр.
    const auto digits = static_cast<double>(
        std::max<std::size_t>(2, std::to_string(studio.code().line_count()).size()));
    const int gutter = static_cast<int>(std::ceil(digits * cw)) + 2 * kCodePad;
    l.gutter = {content.x1, top, std::min(content.x1 + gutter, content.x2), bottom};
    l.text = {std::min(l.gutter.x2 + 2, content.x2), top, std::max(l.gutter.x2 + 2, content.x2 - 2),
              bottom};
    if (error) l.error = {content.x1, bottom, content.x2, content.y2};
    l.rows = std::max(1, (bottom - top) / lh);
    l.columns = std::max(1, static_cast<int>(static_cast<double>(l.text.x2 - l.text.x1) / cw));
    return l;
}

Vec2 CodeWindow::place_of(const TextEdit& edit, const CodeLayout& l, std::size_t at) const {
    const LineColumn p = edit.position(at);
    return {.x = l.text.x1 + (p.column - scroll_column_) * metrics_.char_width,
            .y = static_cast<double>(l.text.y1 + (p.line - scroll_line_) * metrics_.line_height)};
}

std::size_t CodeWindow::offset_at(const TextEdit& edit, const CodeLayout& l, Vec2 p) const {
    const int lh = std::max(1, metrics_.line_height);
    const double cw = std::max(1.0, metrics_.char_width);
    const auto row = static_cast<int>(std::floor((p.y - l.text.y1) / lh));
    const int line = std::clamp(scroll_line_ + row, 0, std::max(0, edit.line_count() - 1));
    const auto column = static_cast<int>(std::lround(std::max(0.0, p.x - l.text.x1) / cw));
    return edit.offset({.line = line, .column = scroll_column_ + column});
}

void CodeWindow::show_caret(const TextEdit& edit, const CodeLayout& l) {
    const LineColumn p = edit.position(edit.caret());
    if (p.line < scroll_line_) scroll_line_ = p.line;
    if (p.line >= scroll_line_ + l.rows) scroll_line_ = p.line - l.rows + 1;
    if (p.column < scroll_column_) scroll_column_ = p.column;
    if (p.column >= scroll_column_ + l.columns) scroll_column_ = p.column - l.columns + 1;
    scroll_line_ = std::clamp(scroll_line_, 0, std::max(0, edit.line_count() - 1));
    scroll_column_ = std::max(0, scroll_column_);
}

void CodeWindow::scroll_by(const TextEdit& edit, const CodeLayout& l, int lines) {
    scroll_line_ = std::clamp(scroll_line_ + lines, 0, std::max(0, edit.line_count() - l.rows));
}

void CodeWindow::reset() {
    scroll_line_ = 0;
    scroll_column_ = 0;
    close_hints();
    menu_.close();
    selecting_ = false;
    clicks_ = 0;
}

// ---- Подсказки ----

void CodeWindow::open_hints(const TextEdit& edit) {
    hints_ = code_hints(edit.text(), edit.caret());
    hint_ = 0;
    hint_scroll_ = 0;
}

void CodeWindow::close_hints() {
    hints_.clear();
    hint_ = 0;
    hint_scroll_ = 0;
}

void CodeWindow::pick_hint(int index) {
    if (hints_.empty()) return;
    hint_ = std::clamp(index, 0, static_cast<int>(hints_.size()) - 1);
    if (hint_ < hint_scroll_) hint_scroll_ = hint_;
    if (hint_ >= hint_scroll_ + kCodeHintRows) hint_scroll_ = hint_ - kCodeHintRows + 1;
}

std::vector<Rect> CodeWindow::hint_rows(const Rect& content, const Studio& studio,
                                        const Measure& measure) const {
    std::vector<Rect> rows;
    if (hints_.empty()) return rows;
    const CodeLayout l = layout(content, studio, measure);
    const Vec2 at = place_of(studio.code(), l, studio.code().caret());
    const int lh = std::max(1, metrics_.line_height);
    const int row_h = lh + 4;
    const int n = std::min(static_cast<int>(hints_.size()) - hint_scroll_, kCodeHintRows);
    // Под строкой курсора; не помещается — над ней.
    const int x1 = std::clamp(static_cast<int>(at.x), content.x1,
                              std::max(content.x1, content.x2 - kCodeHintWidth));
    int y = static_cast<int>(at.y) + lh;
    if (y + n * row_h > content.y2) y = static_cast<int>(at.y) - n * row_h;
    y = std::max(y, content.y1);
    for (int i = 0; i < n; ++i)
        rows.push_back({x1, y + i * row_h, std::min(x1 + kCodeHintWidth, content.x2),
                        y + (i + 1) * row_h - 1});
    return rows;
}

void CodeWindow::insert_hint(Studio& studio, const CodeLayout& l) {
    if (hints_.empty()) return;
    core::apply_hint(studio.code(), hints_.at(static_cast<std::size_t>(hint_)));
    close_hints();
    changed(studio, l, false);
}

// ---- Правка ----

void CodeWindow::changed(Studio& studio, const CodeLayout& l, bool keep_hints) {
    studio.code_changed();
    show_caret(studio.code(), l);
    if (keep_hints)
        open_hints(studio.code());
    else
        close_hints();
}

void CodeWindow::run(Studio& studio, EditCommand command, const CodeLayout& l) {
    TextEdit& edit = studio.code();
    const std::string clip =
        command == EditCommand::Paste && clipboard_.text ? clipboard_.text() : std::string();
    const std::uint64_t before = edit.revision();
    const EditOutcome out = run_command(command, edit, clip);
    if (out.clipboard && clipboard_.set_text) clipboard_.set_text(*out.clipboard);
    if (command == EditCommand::Syntax && out.clipboard) syntax_copied_ = true;
    // Вставка переформатирует код без ошибки (D-111); с ошибкой — как есть.
    if (command == EditCommand::Paste && edit.revision() != before) {
        const CodeChange f = format_code(edit.text(), edit.caret());
        if (!f.error && f.text != edit.text()) edit.replace_all(f.text, f.caret);
    }
    changed(studio, l, false);
}

void CodeWindow::snippet(Studio& studio, CodeButton button, const CodeLayout& l) {
    Snippet s = Snippet::Stage;
    switch (button) {
        case CodeButton::Stage: s = Snippet::Stage; break;
        case CodeButton::Variant: s = Snippet::Variant; break;
        case CodeButton::Condition: s = Snippet::Condition; break;
        case CodeButton::Ramp: s = Snippet::Ramp; break;
        case CodeButton::Format: run(studio, EditCommand::Format, l); return;
        case CodeButton::Syntax: run(studio, EditCommand::Syntax, l); return;
    }
    TextEdit& edit = studio.code();
    const CodeChange c = insert_snippet(edit.text(), edit.caret(), s);
    // Код с ошибкой заготовка не трогает: ошибка — уже внизу окна.
    if (c.error) return;
    edit.replace_all(c.text, c.caret);
    changed(studio, l, false);
}

// ---- Ввод ----

void CodeWindow::click(Studio& studio, const ClickInput& click, const Rect& content,
                       const Measure& measure) {
    const CodeLayout l = layout(content, studio, measure);
    TextEdit& edit = studio.code();
    const Vec2 p = click.position;
    // Открытое меню: ЛКМ — его строка (мимо — закрыть), ПКМ — новое.
    if (menu_.is_open()) {
        if (click.button == MouseButton::Left) {
            if (const std::optional<EditCommand> c = menu_.click(p)) run(studio, *c, l);
            return;
        }
        menu_.close();
    }
    if (hints_open()) {
        const std::vector<Rect> rows = hint_rows(content, studio, measure);
        for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
            if (click.button == MouseButton::Left &&
                rows.at(static_cast<std::size_t>(i)).contains(p)) {
                pick_hint(hint_scroll_ + i);
                insert_hint(studio, l);
                return;
            }
        }
        close_hints();
    }
    const bool in_text = l.text.contains(p) || l.gutter.contains(p);
    if (click.button == MouseButton::Right) {
        if (in_text) {
            const bool has_text = clipboard_.text && !clipboard_.text().empty();
            menu_.open(p, content, edit, has_text);
        }
        return;
    }
    if (click.button != MouseButton::Left) return;
    for (const auto& [button, rect] : l.buttons) {
        if (rect.contains(p)) {
            snippet(studio, button, l);
            return;
        }
    }
    if (!in_text) return;
    // Повторный щелчок рядом и вскоре — двойной (слово), тройной (строка).
    const bool again = clicks_ > 0 && click.time - last_click_ <= kDoubleClick &&
                       std::abs(p.x - last_point_.x) <= kClickSlop &&
                       std::abs(p.y - last_point_.y) <= kClickSlop;
    clicks_ = again ? clicks_ % 3 + 1 : 1;
    last_click_ = click.time;
    last_point_ = p;
    const std::size_t at = offset_at(edit, l, p);
    switch (clicks_) {
        case 1:
            edit.place(at, false);
            selecting_ = true;
            break;
        case 2: edit.select_word(at); break;
        default: edit.select_line(at); break;
    }
    show_caret(edit, l);
}

void CodeWindow::drag(Studio& studio, Vec2 cursor, bool left_held, const Rect& content,
                      const Measure& measure) {
    if (!selecting_) return;
    if (!left_held) {
        selecting_ = false;
        return;
    }
    const CodeLayout l = layout(content, studio, measure);
    TextEdit& edit = studio.code();
    const std::size_t at = offset_at(edit, l, cursor);
    if (at != edit.caret()) edit.place(at, true);
    show_caret(edit, l);
}

bool CodeWindow::key(Studio& studio, const KeyInput& key, const Rect& content,
                     const Measure& measure) {
    const CodeLayout l = layout(content, studio, measure);
    TextEdit& edit = studio.code();
    if (menu_.is_open()) {
        menu_.close();
        if (key.key == Key::Escape) return true;
    }
    if (hints_open()) {
        switch (key.key) {
            case Key::Up: pick_hint(hint_ - 1); return true;
            case Key::Down: pick_hint(hint_ + 1); return true;
            case Key::PageUp: pick_hint(hint_ - kCodeHintRows); return true;
            case Key::PageDown: pick_hint(hint_ + kCodeHintRows); return true;
            case Key::Enter:
            case Key::Tab: insert_hint(studio, l); return true;
            case Key::Escape: close_hints(); return true;
            default: break;  // прочее — как без подсказок
        }
    }
    const auto move = [&](Motion m) {
        edit.move(m, key.shift, l.rows);
        close_hints();
        show_caret(edit, l);
    };
    switch (key.key) {
        case Key::Escape: return false;
        case Key::Left: move(key.ctrl ? Motion::WordLeft : Motion::Left); return true;
        case Key::Right: move(key.ctrl ? Motion::WordRight : Motion::Right); return true;
        case Key::Up: move(Motion::Up); return true;
        case Key::Down: move(Motion::Down); return true;
        case Key::Home: move(key.ctrl ? Motion::DocStart : Motion::Home); return true;
        case Key::End: move(key.ctrl ? Motion::DocEnd : Motion::End); return true;
        case Key::PageUp: move(Motion::PageUp); return true;
        case Key::PageDown: move(Motion::PageDown); return true;
        case Key::Enter:
            edit.enter();
            changed(studio, l, false);
            return true;
        case Key::Tab:
            edit.tab(key.shift);
            changed(studio, l, false);
            return true;
        case Key::Backspace:
            edit.backspace(key.ctrl);
            changed(studio, l, hints_open());
            return true;
        case Key::Delete:
            edit.erase(key.ctrl);
            changed(studio, l, hints_open());
            return true;
        case Key::Space:
            // Пробел — текстом; Ctrl+Space — подсказки на месте курсора.
            if (key.ctrl) open_hints(edit);
            return true;
        case Key::Shortcut:
            if (const std::optional<EditCommand> c = edit_shortcut(key.letter, key.shift))
                run(studio, *c, l);
            return true;
        // Буквы — текстом (text).
        case Key::R:
        case Key::M: return true;
    }
    return true;
}

void CodeWindow::text(Studio& studio, const TextInput& text, const Rect& content,
                      const Measure& measure) {
    const CodeLayout l = layout(content, studio, measure);
    menu_.close();
    studio.code().type(text.text);
    changed(studio, l, opens_hints(text.text));
}

void CodeWindow::wheel(const Studio& studio, const WheelInput& wheel, const Rect& content,
                       const Measure& measure) {
    const CodeLayout l = layout(content, studio, measure);
    const auto notches = static_cast<int>(std::lround(wheel.y));
    // От себя — вверх.
    scroll_by(studio.code(), l, -notches * kCodeWheelLines);
}

}  // namespace aim::core
