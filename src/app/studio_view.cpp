#include "app/studio_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <string>
#include <utility>
#include <vector>

#include "app/panels_view.h"
#include "core/catalog.h"
#include "core/code_assist.h"
#include "core/code_window.h"
#include "core/dock.h"
#include "core/edit_menu.h"
#include "core/lang.h"
#include "core/studio_lists.h"
#include "core/studio_panes.h"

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
        const auto index = static_cast<std::size_t>(w.hint_scroll()) + static_cast<std::size_t>(i);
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

// Строка окна: подпись слева (бледнее — не действует), значение — между
// «−» и «+» или, без них, справа цветом акцента.
void pane_line(Canvas& c, const core::Theme& th, const core::PaneRow& r, std::string_view label,
               const std::string& value, bool active, bool steps) {
    c.fill_round_rect(r.box, 6, 6, th.row);
    const int right = steps ? r.minus.x1 - 4 : r.box.x2 - 8 - c.text_width(value, kText);
    const int x1 = r.box.x1 + 8;
    c.text_left(x1, r.box.y1, std::max(x1, right), r.box.y2,
                fit_text(c, label, std::max(0, right - x1)), kText, active ? th.text : th.text_dim);
    if (!steps) {
        c.text_left(r.box.x2 - 8 - c.text_width(value, kText), r.box.y1, r.box.x2, r.box.y2, value,
                    kText, active ? th.accent : th.text_dim);
        return;
    }
    steppers(c, th, r.minus, r.plus);
    const int w = r.plus.x1 - r.minus.x2;
    c.text_centered(Rect{r.minus.x2, r.box.y1, r.plus.x1, r.box.y2}, fit_text(c, value, w - 4),
                    kText, active ? th.text : th.text_dim);
}

// Полоса прокрутки справа у строк, если видны не все.
void pane_bar(Canvas& c, const core::Theme& th, const Rect& content, int top, int first,
              int visible, int total) {
    list_bar(c, th, Rect{content.x2 - 4, top, content.x2 - 1, content.y2 - 2}, first, visible,
             total);
}

void render_options(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                    const Rect& content) {
    const core::StudioPanes& panes = screen.panes();
    const core::OptionsView v = panes.options_view(content, screen.studio());
    const core::StudioState s = screen.studio().state();
    const core::MeasureOptions& o = s.stages.at(static_cast<std::size_t>(panes.stage_in(s)))
                                        .variants.at(static_cast<std::size_t>(panes.variant_in(s)));
    // «Заготовки: …» (D-92): отмеченные через «+»; не влезают — первая и
    // сколько ещё.
    const Rect& line = v.presets;
    c.fill_round_rect(line, 6, 6, panes.presets_open() ? th.control : th.row);
    const std::string_view label = core::tr("Заготовки: ");
    const int lx = line.x1 + 8 + c.text_width(label, kText);
    c.text_left(line.x1 + 8, line.y1, lx, line.y2, label, kText, th.label);
    const std::vector<int>& marks = panes.preset_marks();
    std::string text;
    for (const int i : marks)
        text += (text.empty() ? "" : " + ") + std::string(preset_name(i));
    if (marks.empty()) text = "▼";
    c.text_left(lx, line.y1, line.x2 - 8, line.y2, fit_text(c, text, line.x2 - 8 - lx), kText,
                marks.empty() ? th.text_dim : th.text);
    for (const auto& [row, r] : v.rows)
        pane_line(c, th, r, core::option_label(o, row), core::option_value(o, row), true,
                  !core::option_toggles(row));
    if (!v.rows.empty())
        pane_bar(c, th, content, v.rows.front().second.box.y1, v.scroll,
                 static_cast<int>(v.rows.size()), v.total);
    // Открытый список — поверх строк: отметка, имя; не подходит — бледнее.
    for (const auto& [i, r] : v.preset_items) {
        const bool marked = std::ranges::find(marks, i) != marks.end();
        const double share = marked || core::preset_fits(marks, i) ? 1.0 : 0.35;
        c.fill_rect(r.x1, r.y1, r.x2, r.y2 + core::kPaneGap, th.background);
        c.fill_rect(r.x1, r.y1, r.x2, r.y2 + core::kPaneGap, marked ? th.control : th.panel);
        c.fill_circle(r.x1 + 12, (r.y1 + r.y2) / 2, 4,
                      faded(th.presets.at(static_cast<std::size_t>(i)), share));
        c.text_left(r.x1 + 24, r.y1, r.x2 - 4, r.y2, fit_text(c, preset_name(i), r.x2 - r.x1 - 28),
                    marked ? kTextBold : kText, faded(th.text, share));
    }
}

void render_stages(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                   const Rect& content) {
    const core::StudioPanes& panes = screen.panes();
    const core::Measure measure = [&](std::string_view s) { return c.text_width(s, kText); };
    const core::StagesView v = panes.stages_view(content, screen.studio(), measure);
    const core::StudioState s = screen.studio().state();
    const auto stages = static_cast<int>(s.stages.size());
    const int st = panes.stage_in(s);
    const int va = panes.variant_in(s);
    const core::Stage& stage = s.stages.at(static_cast<std::size_t>(st));
    // Вкладки этапов и вариантов: правимая — акцентом, «+» — последней.
    const auto tabs = [&](const Rect& label_rect, std::string_view label,
                          const std::vector<Rect>& tabs_of, int count, int current) {
        c.text_left(label_rect.x1, label_rect.y1, label_rect.x2, label_rect.y2, label, kText,
                    th.label);
        for (int i = 0; i < static_cast<int>(tabs_of.size()); ++i) {
            const Rect& r = tabs_of.at(static_cast<std::size_t>(i));
            c.fill_round_rect(r, 5, 5, i == current ? th.accent : th.row);
            c.text_centered(r, i < count ? std::to_string(i + 1) : std::string("+"), kText,
                            i == current ? th.background : th.text);
        }
    };
    tabs(v.stage_label, core::tr("Этап:"), v.stage_tabs, stages, st);
    tabs(v.variant_label, core::tr("Вариант:"), v.variant_tabs,
         static_cast<int>(stage.variants.size()), va);
    const core::MeasureOptions& shown = stage.variants.at(static_cast<std::size_t>(va));
    const bool accuracy = std::ranges::any_of(stage.variants, core::accuracy_applies);
    const bool reaction = std::ranges::any_of(stage.variants, core::reaction_applies);
    const bool hold = std::ranges::any_of(stage.variants, core::hold_applies);
    for (const auto& [row, r] : v.rows) {
        std::string label(core::stage_label(row));
        std::string value = core::stage_value(stage, shown, row);
        bool active = true;
        bool steps = true;
        switch (row) {
            case core::StageRow::Accuracy: active = accuracy; break;
            case core::StageRow::Reaction: active = reaction; break;
            case core::StageRow::Hold: active = hold; break;
            case core::StageRow::Attempts: active = core::has_condition(stage); break;
            case core::StageRow::Adapt: steps = false; break;
            case core::StageRow::AdaptEasy:
            case core::StageRow::AdaptHard:
            case core::StageRow::AdaptSteps: active = stage.adapt.active(); break;
            case core::StageRow::Move:
                label = core::trf("Этап {} из {}: сдвинуть", st + 1, stages);
                value.clear();
                active = stages > 1;
                break;
            case core::StageRow::DeleteStage:
                label = core::trf("Удалить этап {}", st + 1);
                value.clear();
                active = stages > 1;
                steps = false;
                break;
            case core::StageRow::DeleteVariant:
                label = core::trf("Удалить вариант {}", va + 1);
                value.clear();
                active = stage.variants.size() > 1;
                steps = false;
                break;
        }
        pane_line(c, th, r, label, value, active, steps);
        // Сдвиг — «◀»/«▶» на месте «−»/«+».
        if (row == core::StageRow::Move) {
            for (const auto& [b, mark] : {std::pair{r.minus, "◀"}, std::pair{r.plus, "▶"}}) {
                c.fill_round_rect(b, 5, 5, active ? th.control : th.row);
                c.text_centered(b, mark, kText, active ? th.text : th.text_dim);
            }
        }
    }
    if (!v.rows.empty())
        pane_bar(c, th, content, v.rows.front().second.box.y1, v.scroll,
                 static_cast<int>(v.rows.size()), v.total);
}

void render_about(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                  const Rect& content) {
    const core::StudioPanes& panes = screen.panes();
    const core::StudioState s = screen.studio().state();
    const core::AboutView v = panes.about_view(content);
    for (const auto& [line, r] : v.lines) {
        const bool typing = panes.typing() == line;
        c.fill_round_rect(r, 6, 6, th.row);
        if (typing) c.stroke_round_rect(r, 6, 6, {.color = th.accent});
        std::string label;
        std::string value;
        switch (line) {
            case core::AboutLine::Name:
                label = core::tr("Сценарий: ");
                value = panes.field(line);
                break;
            case core::AboutLine::Description: label = core::tr("Описание:"); break;
            case core::AboutLine::Difficulty:
                label = core::tr("Сложность");
                value = core::difficulty_name(s.about.difficulty);
                break;
            case core::AboutLine::Tags:
                label = core::tr("Метки:");
                value = panes.field(line);
                break;
            case core::AboutLine::Author:
                label = core::tr("Автор:");
                value = panes.field(line);
                break;
            // Версия — сама: растёт раз за открытие вкладки (D-102).
            case core::AboutLine::Version: label = core::trf("Версия {}", s.about.version); break;
        }
        const int x1 = r.x1 + 8;
        const int lx = x1 + c.text_width(label, kText) + 6;
        if (line == core::AboutLine::Description) {
            // Описание: подпись и счёт знаков сверху, текст — строками ниже;
            // при наборе — последние строки, иначе первые.
            const int head = r.y1 + core::kPaneRowH;
            c.text_left(x1, r.y1, r.x2 - 8, head, label, kText, th.label);
            const std::string& text = panes.field(line);
            const std::string count =
                std::format("{}/{}", core::utf8_length(text), core::kMaxDescription);
            c.text_left(r.x2 - 8 - c.text_width(count, kText), r.y1, r.x2 - 8, head, count, kText,
                        th.text_dim);
            const int lh = c.line_height(kText);
            const int lines = std::max(1, (r.y2 - head - 2) / lh);
            std::vector<std::string> wrapped = c.wrap(text, kText, r.x2 - x1 - 12);
            if (wrapped.empty()) wrapped.emplace_back();
            const auto first =
                typing ? std::max<std::ptrdiff_t>(0, std::ssize(wrapped) - lines) : 0;
            const auto end = std::min<std::ptrdiff_t>(std::ssize(wrapped), first + lines);
            int y = head;
            for (auto i = first; i < end; ++i, y += lh)
                c.text(x1, y, wrapped.at(static_cast<std::size_t>(i)), kText, th.text);
            if (typing) {
                const int caret =
                    x1 + c.text_width(wrapped.at(static_cast<std::size_t>(end - 1)), kText);
                c.fill_rect(caret, y - lh + 2, caret + 2, y - 2, th.accent);
            }
            continue;
        }
        c.text_left(x1, r.y1, std::min(lx, r.x2 - 8), r.y2, fit_text(c, label, r.x2 - 16), kText,
                    line == core::AboutLine::Version ? th.text_dim : th.label);
        const bool dim = line == core::AboutLine::Version;
        const int room = r.x2 - 8 - lx - (typing ? 4 : 0);
        // При наборе — конец поля, он и набирается.
        const core::Measure measure = [&](std::string_view t) { return c.text_width(t, kText); };
        const std::string shown = typing ? core::fit_left("", value, std::max(0, room), measure)
                                         : fit_text(c, value, room);
        c.text_left(lx, r.y1, r.x2 - 8, r.y2, shown, kText,
                    line == core::AboutLine::Difficulty ? th.accent
                    : dim                               ? th.text_dim
                                                        : th.text);
        if (typing) {
            const int caret = lx + c.text_width(shown, kText);
            c.fill_rect(caret, r.y1 + 5, caret + 2, r.y2 - 5, th.accent);
        }
    }
}

// Кнопки списка: «Точно удалить?» — цветом предупреждения; без выбора —
// бледнее.
void list_buttons(Canvas& c, const core::Theme& th, const core::ListView& v, bool selected,
                  bool pinned, bool armed) {
    for (const auto& [b, r] : v.buttons) {
        const bool needs = b == core::ListButton::Open || b == core::ListButton::Pin ||
                           b == core::ListButton::Export || b == core::ListButton::Delete;
        const core::Rgba color = b == core::ListButton::Delete && armed ? th.warn : th.control;
        c.fill_round_rect(r, 5, 5, !needs || selected ? color : faded(color, 0.4));
        c.text_centered(r, fit_text(c, core::list_button_label(b, pinned, armed), r.x2 - r.x1 - 4),
                        kText, th.text);
    }
}

// Строка списка: имя (сценарий вкладки — жирным, открытый вкладкой — с
// чертой акцентом слева), метка сложности и «закреплён» справа — если имени
// остаётся место.
void list_row(Canvas& c, const core::Theme& th, const Rect& r, const std::string& title,
              core::Difficulty d, bool pinned, bool selected, bool open, bool current) {
    constexpr int kTitleRoom = 90;
    c.fill_round_rect(r, 6, 6, selected ? th.control : th.row);
    if (open) c.fill_rect(r.x1, r.y1 + 3, r.x1 + 3, r.y2 - 3, th.accent);
    int right = r.x2 - 8;
    const std::string_view mark = core::tr("закреплён");
    if (const int w = c.text_width(mark, kText);
        pinned && right - w - 8 - static_cast<int>(d) * 9 - (r.x1 + 10) >= kTitleRoom) {
        right -= w;
        c.text_left(right, r.y1, r.x2 - 8, r.y2, mark, kText, th.text_dim);
        right -= 8;
    }
    const int marks = static_cast<int>(d) * 9;
    if (marks > 0) {
        right -= marks;
        difficulty_mark(c, th, right, (r.y1 + r.y2) / 2, d);
        right -= 6;
    }
    const Font font = current ? kTextBold : kText;
    const int x1 = r.x1 + 10;
    c.text_left(x1, r.y1, std::max(x1, right), r.y2,
                fit_text(c, title, std::max(0, right - x1), font), font, th.text);
}

void render_scenarios(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                      const core::ScenarioReplays& doomed, const Rect& content) {
    const core::Studio& studio = screen.studio();
    const core::StudioLists& lists = screen.lists();
    const core::Measure measure = [&](std::string_view s) { return c.text_width(s, kText); };
    const core::ListView v = lists.scenarios_view(content, studio, measure);
    const core::Profile& p = studio.profile();
    const int selected = lists.selected();
    list_buttons(c, th, v, selected > 0, selected > 0 && core::is_pinned(p, selected),
                 lists.delete_armed());
    const core::Scenario* current = studio.scenario();
    for (const core::ListRow& row : v.rows) {
        const core::Scenario& s = p.scenarios.at(static_cast<std::size_t>(row.item));
        list_row(c, th, row.rect, core::scenario_title(s), s.about.difficulty,
                 core::is_pinned(p, s.id), s.id == selected, studio.tab_of(s.id).has_value(),
                 current != nullptr && current->id == s.id);
    }
    if (v.rows.empty() && !v.buttons.empty()) {
        const int top = v.buttons.back().second.y2 + core::kPaneGap;
        c.text_centered(Rect{content.x1, top, content.x2, std::min(top + 40, content.y2)},
                        fit_text(c, core::tr("Своих сценариев нет"), content.x2 - content.x1 - 12),
                        kText, th.text_dim);
    }
    if (!v.rows.empty())
        pane_bar(c, th, content, v.rows.front().rect.y1, v.scroll, static_cast<int>(v.rows.size()),
                 v.total);
    // Удаление ждёт второго щелчка: реплеи уходят вместе со сценарием
    // (D-87) — сколько и сколько избранных, полосой внизу окна.
    if (lists.delete_armed() && doomed.total() > 0) {
        const Rect strip{content.x1, content.y2 - core::kPaneRowH, content.x2, content.y2};
        c.fill_rect(strip.x1, strip.y1, strip.x2, strip.y2, th.panel);
        c.text_centered(strip,
                        fit_text(c,
                                 core::trf("И его реплеи: {}, избранных — {}", doomed.total(),
                                           doomed.favorites()),
                                 strip.x2 - strip.x1 - 12),
                        kText, th.warn);
    }
}

void render_presets(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                    const Rect& content) {
    const core::Studio& studio = screen.studio();
    const core::StudioLists& lists = screen.lists();
    const core::Measure measure = [&](std::string_view s) { return c.text_width(s, kText); };
    const core::ListView v = lists.presets_view(content, studio, measure);
    const core::Profile& p = studio.profile();
    const int entry = lists.entry();
    list_buttons(c, th, v, true, core::is_pinned(p, core::preset_id(entry)), false);
    // Фильтр над списком (D-102, D-105): «N из M», когда не «все».
    filter_bar(c, th, v.filter, lists.presets_filter(studio), "все упражнения", v.total, v.all);
    for (const core::ListRow& row : v.rows) {
        const core::Scenario s = core::catalog_scenario(row.item);
        list_row(c, th, row.rect, core::scenario_title(s), core::catalog_difficulty(row.item),
                 core::is_pinned(p, core::preset_id(row.item)), row.item == entry, false, false);
    }
    if (!v.rows.empty())
        pane_bar(c, th, content, v.rows.front().rect.y1, v.scroll, static_cast<int>(v.rows.size()),
                 v.total);
    // Описание выбранной записи (D-105).
    const Rect& d = v.description;
    if (d.y2 <= d.y1) return;
    c.fill_round_rect(d, 6, 6, th.row);
    const int lh = c.line_height(kText);
    const std::vector<std::string> lines =
        c.wrap(core::catalog_description(entry), kText, d.x2 - d.x1 - 16);
    int y = d.y1 + 4;
    for (std::size_t i = 0; i < lines.size() && y + lh <= d.y2; ++i, y += lh)
        c.text(d.x1 + 8, y, lines.at(i), kText, th.text_dim);
}

// Показ замера (D-101) — 4:3 посередине окна.
void render_preview(Canvas& c, const core::Theme& th, WizardPreview& preview, const Rect& content,
                    core::Nanoseconds now) {
    const int w = content.x2 - content.x1 - 2 * core::kPanePad;
    const int h = content.y2 - content.y1 - 2 * core::kPanePad;
    const int fw = std::min(w, h * 4 / 3);
    const int fh = fw * 3 / 4;
    const int x = (content.x1 + content.x2 - fw) / 2;
    const int y = (content.y1 + content.y2 - fh) / 2;
    if (fw <= 0 || fh <= 0) return;
    preview.render(c, th, Rect{x, y, x + fw, y + fh}, now);
}

// Нейросеть (D-98) — вид редактора в месте окна; окно мало — просьба
// растянуть.
void render_ai_pane(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                    const core::AiPanel& ai, const Rect& content) {
    if (const std::optional<Rect> area = screen.ai_area()) {
        render_ai(c, th, ai, *area);
        return;
    }
    const int w = content.x2 - content.x1 - 2 * kTitlePad;
    c.text_centered(
        content,
        fit_text(c, core::trf("Нейросети нужно окно от {}×{}", core::kAiMinW, core::kAiMinH), w),
        kText, th.text_dim);
}

void render_pane(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                 const core::AiPanel& ai, const core::ScenarioReplays& doomed,
                 WizardPreview& preview, const core::DockPane& p, bool focused, core::Vec2 mouse,
                 core::Nanoseconds now) {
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
    // Списки — и без вкладок.
    if (p.window == core::DockWindow::Scenarios) {
        render_scenarios(c, th, screen, doomed, p.content);
        return;
    }
    if (p.window == core::DockWindow::Presets) {
        render_presets(c, th, screen, p.content);
        return;
    }
    // Предпросмотр — и записи каталога без вкладок.
    if (p.window == core::DockWindow::Preview) {
        render_preview(c, th, preview, p.content, now);
        return;
    }
    if (screen.studio().scenario() != nullptr) {
        switch (p.window) {
            case core::DockWindow::Options: render_options(c, th, screen, p.content); return;
            case core::DockWindow::Stages: render_stages(c, th, screen, p.content); return;
            case core::DockWindow::About: render_about(c, th, screen, p.content); return;
            case core::DockWindow::Ai: render_ai_pane(c, th, screen, ai, p.content); return;
            case core::DockWindow::Scenarios:
            case core::DockWindow::Presets:
            case core::DockWindow::Code:
            case core::DockWindow::Preview: break;
        }
    }
    // Окна сценария без вкладок — пусто, как у «Кода».
    const int w = p.content.x2 - p.content.x1 - 2 * kTitlePad;
    c.text_centered(p.content, fit_text(c, core::tr("Нет открытых сценариев"), w), kText,
                    th.text_dim);
}

}  // namespace

void render_studio(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                   const core::AiPanel& ai, const core::ScenarioReplays& doomed,
                   WizardPreview& preview, core::Vec2 mouse, core::Nanoseconds now) {
    const core::StudioView v = screen.view();
    c.clear(th.background);
    render_bar(c, th, screen, v, mouse);
    for (const core::DockPane& p : v.dock.panes)
        render_pane(c, th, screen, ai, doomed, preview, p, screen.focus() == p.window, mouse, now);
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
