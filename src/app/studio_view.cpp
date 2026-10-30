#include "app/studio_view.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "app/panels_view.h"
#include "core/code_assist.h"
#include "core/code_window.h"
#include "core/dock.h"
#include "core/edit_menu.h"
#include "core/lang.h"

namespace aim::app {

using core::Rect;

namespace {

constexpr int kTitlePad = 6;

void render_bar(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                const core::StudioView& v, core::Vec2 mouse) {
    const Rect& area = screen.area();
    c.fill_rect(area.x1, area.y1, area.x2, area.y1 + core::kStudioBar, th.panel);
    const core::Studio& studio = screen.studio();
    // Вкладки: выбранная — ярче; «×» под курсором — ярче.
    for (const core::StudioTabView& t : v.tabs) {
        const bool on = t.tab == studio.current();
        c.fill_round_rect(t.rect, 6, 6, on ? th.control : th.row);
        const int x1 = t.rect.x1 + core::kStudioTabPad;
        const int x2 = t.close.x1 - 2;
        c.text_left(x1, t.rect.y1, x2, t.rect.y2, fit_text(c, screen.tab_title(t.tab), x2 - x1),
                    kText, on ? th.text : th.text_dim);
        c.text_centered(t.close, "×", kText, t.close.contains(mouse) ? th.text : th.text_dim);
    }
    if (v.tabs.empty() && !v.buttons.empty()) {
        const int x2 = v.buttons.front().rect.x1 - core::kStudioTabPad;
        const int x1 = area.x1 + core::kStudioTabPad;
        c.text_left(x1, area.y1 + 2, x2, area.y1 + core::kStudioBar,
                    fit_text(c, core::tr("Нет открытых сценариев"), x2 - x1), kText, th.text_dim);
    }
    // Кнопки: «Начать» — без вкладки бледнее.
    for (const core::StudioButtonView& b : v.buttons) {
        const bool start = b.button == core::StudioButton::Start;
        const core::Rgba color = start ? th.good : th.control;
        const bool active = !start || studio.scenario() != nullptr;
        c.fill_round_rect(b.rect, 6, 6, active ? color : faded(color, 0.4));
        c.text_centered(b.rect, core::studio_button_label(b.button), kText, th.text);
    }
}

core::Rgba token_color(const core::Theme& th, core::CodeToken token) {
    switch (token) {
        case core::CodeToken::Key: return th.accent;
        case core::CodeToken::String: return th.good;
        case core::CodeToken::Number: return th.gold;
        case core::CodeToken::Word: return th.warn;
        case core::CodeToken::Punct: break;
    }
    return th.text_dim;
}

// Код вкладки моноширинным шрифтом (D-111): номера строк, выделение,
// подсветка, курсор, ошибка — подчёркнута и текстом внизу.
void render_code_text(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                      const core::CodeLayout& l, bool focused) {
    const core::Studio& studio = screen.studio();
    const core::CodeWindow& w = screen.code();
    const core::TextEdit& edit = studio.code();
    const core::CodeMetrics& m = w.metrics();
    const int lh = m.line_height;
    const double cw = m.char_width;
    const auto x_of = [&](int column) {
        return l.text.x1 + static_cast<int>(std::lround((column - w.scroll_column()) * cw));
    };
    c.fill_rect(l.gutter.x1, l.gutter.y1, l.gutter.x2, l.gutter.y2, th.row);
    const auto [sel_from, sel_to] = edit.selection();
    const std::optional<core::CodeError>& error = studio.code_error();
    std::pair<std::size_t, std::size_t> bad{0, 0};
    if (error) bad = core::error_range(edit.text(), error->place.at);
    for (int r = 0; r < l.rows; ++r) {
        const int line = w.scroll_line() + r;
        if (line >= edit.line_count()) break;
        const int y = l.text.y1 + r * lh;
        const std::string number = std::to_string(line + 1);
        c.text(l.gutter.x2 - core::kCodePad - c.text_width(number, kText) + 1, y, number, kText,
               th.text_dim);
        const std::size_t start = edit.offset({.line = line, .column = 0});
        const std::size_t end = start + edit.line(line).size();
        const auto column = [&](std::size_t at) { return edit.position(at).column; };
        // Выделение: за концом строки — ещё знак (перевод строки выделен).
        if (sel_from < sel_to && sel_from <= end && sel_to > start) {
            const int x1 = std::max(l.text.x1, x_of(column(std::max(sel_from, start))));
            int x2 = x_of(column(std::min(sel_to, end)));
            if (sel_to > end) x2 += static_cast<int>(std::lround(cw));
            x2 = std::min(x2, l.text.x2);
            if (x2 > x1) c.fill_rect(x1, y, x2, y + lh, faded(th.accent, 0.35));
        }
        for (const core::CodeRun& run :
             core::code_runs(edit.line(line), w.scroll_column(), l.columns))
            c.text(x_of(run.column), y, run.text, kText, token_color(th, run.token));
        // Ошибка: её место на этой строке — подчёркнуто; конец текста — знак.
        if (error && bad.first >= start && bad.first <= end) {
            const int x1 = std::max(l.text.x1, x_of(column(bad.first)));
            int x2 = x_of(column(std::min(bad.second, end)));
            x2 = std::min(std::max(x2, x1 + static_cast<int>(std::lround(cw))), l.text.x2);
            c.fill_rect(x1, y + lh - 2, x2, y + lh, th.warn);
        }
        // Курсор — у окна с фокусом.
        if (focused && edit.caret() >= start && edit.caret() <= end) {
            const int x = x_of(column(edit.caret()));
            if (x >= l.text.x1 && x < l.text.x2) c.fill_rect(x, y, x + 2, y + lh, th.text);
        }
    }
}

void render_code(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                 const core::DockPane& p, bool focused, core::Vec2 mouse) {
    const core::Studio& studio = screen.studio();
    if (studio.scenario() == nullptr) {
        const int w = p.content.x2 - p.content.x1 - 2 * kTitlePad;
        c.text_centered(p.content, fit_text(c, core::tr("Нет открытых сценариев"), w), kText,
                        th.text_dim);
        return;
    }
    const core::CodeWindow& w = screen.code();
    const core::Measure measure = [&](std::string_view s) { return c.text_width(s, kText); };
    const core::CodeLayout l = w.layout(p.content, studio, measure);
    for (const auto& [button, r] : l.buttons) {
        c.fill_round_rect(r, 5, 5, r.contains(mouse) ? th.control : th.row);
        c.text_centered(r, core::code_button_label(button), kText, th.text);
    }
    // Код — моноширинным шрифтом при любой настройке «Шрифт» (D-43).
    const Family family = c.family();
    c.set_family(Family::Mono);
    render_code_text(c, th, screen, l, focused);
    c.set_family(family);
    if (const std::optional<core::CodeError>& error = studio.code_error()) {
        const Rect& e = l.error;
        c.fill_rect(e.x1, e.y1, e.x2, e.y2, th.row);
        const std::string text = core::trf("Строка {}, столбец {}: {}", error->place.line,
                                           error->place.column, error->message);
        c.text_left(e.x1 + kTitlePad, e.y1 + 2, e.x2 - kTitlePad, e.y2,
                    fit_text(c, text, e.x2 - e.x1 - 2 * kTitlePad), kText, th.warn);
    }
    // Подсказки — у курсора: ключ или значение и что это для игрока; цвет
    // панели темы полупрозрачен — под ним фон окна.
    const std::vector<Rect> rows = w.hint_rows(p.content, studio, measure);
    c.set_family(Family::Mono);
    int label_w = 0;
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto index = static_cast<std::size_t>(w.hint_scroll() + i);
        label_w = std::max(label_w, c.text_width(w.hints().at(index).label, kText));
    }
    if (!rows.empty()) label_w = std::min(label_w, (rows.front().x2 - rows.front().x1) / 2);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const Rect& r = rows.at(static_cast<std::size_t>(i));
        const int index = w.hint_scroll() + i;
        const core::CodeHint& hint = w.hints().at(static_cast<std::size_t>(index));
        c.fill_rect(r.x1, r.y1, r.x2, r.y2 + 1, th.background);
        c.fill_rect(r.x1, r.y1, r.x2, r.y2 + 1, index == w.hint() ? th.control : th.panel);
        c.text_left(r.x1 + 4, r.y1 + 2, r.x1 + 4 + label_w, r.y2, fit_text(c, hint.label, label_w),
                    kText, th.text);
        const int x = r.x1 + 4 + label_w + 8;
        c.text_left(x, r.y1 + 2, r.x2 - 4, r.y2, fit_text(c, hint.about, r.x2 - 4 - x), kText,
                    th.text_dim);
    }
    if (!rows.empty())
        c.stroke_round_rect({rows.front().x1, rows.front().y1, rows.back().x2, rows.back().y2 + 1},
                            1, 1, {.color = th.panel_border});
    c.set_family(family);
    // Контекстное меню — поверх всего окна.
    if (const core::EditMenu& menu = w.menu(); menu.is_open()) {
        const int hovered = menu.row_at(mouse);
        const Rect f = menu.frame();
        c.fill_rect(f.x1, f.y1, f.x2, f.y2, th.background);
        c.fill_rect(f.x1, f.y1, f.x2, f.y2, th.panel);
        for (int i = 0; i < static_cast<int>(menu.rows().size()); ++i) {
            const core::EditMenuRow& row = menu.rows().at(static_cast<std::size_t>(i));
            if (i == hovered && row.enabled)
                c.fill_rect(row.rect.x1, row.rect.y1, row.rect.x2, row.rect.y2, th.control);
            c.text_left(row.rect.x1 + 8, row.rect.y1, row.rect.x2 - 4, row.rect.y2,
                        core::command_label(row.command), kText,
                        row.enabled ? th.text : th.text_dim);
        }
        c.stroke_round_rect(menu.frame(), 1, 1, {.color = th.panel_border});
    }
}

void render_pane(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                 const core::DockPane& p, bool focused, core::Vec2 mouse) {
    c.fill_rect(p.frame.x1, p.frame.y1, p.frame.x2, p.frame.y2, th.panel);
    c.fill_rect(p.title.x1, p.title.y1, p.title.x2, p.title.y2, th.row);
    c.stroke_round_rect(p.frame, 1, 1, {.color = focused ? th.accent : th.panel_border});
    const int x1 = p.title.x1 + kTitlePad;
    const int x2 = p.collapse.x1 - 2;
    c.text_left(x1, p.title.y1, x2, p.title.y2,
                fit_text(c, core::dock_title(p.window), x2 - x1, kTextBold), kTextBold,
                focused ? th.text : th.label);
    c.text_centered(p.collapse, "—", kText, p.collapse.contains(mouse) ? th.text : th.text_dim);
    if (p.window == core::DockWindow::Code) {
        render_code(c, th, screen, p, focused, mouse);
        return;
    }
    // Что в окне — следующие шаги «Конструктора».
    const int w = p.content.x2 - p.content.x1 - 2 * kTitlePad;
    c.text_centered(p.content, fit_text(c, core::tr("Окно — в следующих шагах"), w), kText,
                    th.text_dim);
}

}  // namespace

void render_studio(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                   core::Vec2 mouse) {
    const core::StudioView v = screen.view();
    c.clear(th.background);
    render_bar(c, th, screen, v, mouse);
    for (const core::DockPane& p : v.dock.panes)
        render_pane(c, th, screen, p, screen.focus() == p.window, mouse);
    // Разделитель под курсором или тот, что тянут, — акцентом.
    for (const core::DockSplitter& s : v.dock.splitters)
        if (s.rect.contains(mouse))
            c.fill_rect(s.rect.x1, s.rect.y1, s.rect.x2, s.rect.y2,
                        screen.dragging() ? th.accent : faded(th.accent, 0.5));
    // Ярлыки свёрнутых — полосой внизу: щелчок — окно на месте.
    for (const core::DockLabel& l : v.dock.labels) {
        c.fill_round_rect(l.rect, 4, 4, l.rect.contains(mouse) ? th.control : th.row);
        c.text_centered(l.rect, core::dock_title(l.window), kText, th.text);
    }
}

}  // namespace aim::app
