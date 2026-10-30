#include "app/menu_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "app/draw_util.h"
#include "app/panels_view.h"
#include "app/studio_view.h"
#include "core/lang.h"
#include "core/layout.h"
#include "core/profile_file.h"
#include "core/records.h"

namespace aim::app {

namespace {

using core::Rect;
constexpr int kW = core::kW;
constexpr int kH = core::kH;

// DrawBezierLine (Base.pas): 51 точка кривой, ломаной пером.
void bezier(Canvas& c, IntPoint p1, IntPoint c1, IntPoint c2, IntPoint p2, Pen pen) {
    constexpr int kPoints = 51;  // шаг 0,02
    std::array<IntPoint, kPoints> pts{};
    double t = 0.0;
    for (IntPoint& p : pts) {
        const double nt = 1 - t;
        const auto at = [&](int a, int b, int cc, int d) {
            return round_int(nt * nt * nt * a + 3 * nt * nt * t * b + 3 * nt * t * t * cc +
                             t * t * t * d);
        };
        p = {at(p1.x, c1.x, c2.x, p2.x), at(p1.y, c1.y, c2.y, p2.y)};
        t += 0.02;
    }
    c.polyline(pts, pen);
}

// Анимация набора kind (kPresets) на плашке-превью: центр (ax, ay), timer —
// время в меню, мс. Круги — цвета целей темы.
void render_preview(Canvas& c, const core::Theme& theme, int kind, int ax, int ay,
                    long long timer) {
    const auto timer_mod = [&](long long m) { return static_cast<double>(timer % m); };
    const double t = timer_mod(2000) / 2000;
    const auto cross = [&](int cx, int cy, core::Rgba color) {
        c.line(cx - 6, cy, cx + 6, cy, {.color = color});
        c.line(cx, cy - 6, cx, cy + 6, {.color = color});
    };
    const auto fading = [](double u) {
        return u > 0.85 ? round_int(255 * (1 - (u - 0.85) / 0.15)) : 255;
    };
    // Круг превью: заливка дважды — плотнее, как у целей; обводка и крест.
    const auto target = [&](int cx, int r, core::Rgba fill, core::Rgba line) {
        c.fill_circle(cx, ay, r, fill);
        c.fill_circle(cx, ay, r, fill);
        c.stroke_circle(cx, ay, r, {.color = line, .width = 2});
        cross(cx, ay, line);
    };
    switch (kind) {
        case 0: {  // окно меняет цвет: пауза, затем сигнал на 0,6 с
            const double cycle = timer_mod(2400) / 2400;
            const bool lit = cycle > 0.75;
            c.fill_round_rect(ax - 90, ay - 50, ax + 90, ay + 50, 10, 10,
                              lit ? theme.signal : theme.background);
            if (lit)
                c.text_centered(ax - 90, ay - 50, ax + 90, ay + 50, core::tr("Жми!"), kText,
                                theme.text);
            break;
        }
        case 1: {  // появление и сжатие
            const int r = std::max(round_int(48 * (1 - t)), 4);
            const int alpha = fading(t);
            target(ax, r, with_alpha(theme.target_left, alpha), with_alpha(theme.text, alpha));
            break;
        }
        case 2: {  // синий и красный по очереди
            const double phase = timer_mod(4000) / 2000;
            const core::Rgba col =
                static_cast<int>(phase) % 2 == 0 ? theme.target_left : theme.target_right;
            const double t2 = phase - std::floor(phase);
            const int r = std::max(round_int(42 * (1 - t2)), 4);
            const int alpha = fading(t2);
            target(ax, r, with_alpha(col, alpha), with_alpha(theme.text, alpha));
            break;
        }
        case 3: {  // движение со следом
            const int offset = round_int(55 * std::sin(static_cast<double>(timer) / 700));
            constexpr int kR = 20;
            for (int i = 1; i <= 6; ++i) {
                const int trail_alpha = 60 - i * 10;
                const int trail_off =
                    round_int(55 * std::sin(static_cast<double>(timer - 40LL * i) / 700));
                c.fill_circle(ax + trail_off, ay, kR - i * 2,
                              with_alpha(theme.target_left, trail_alpha));
            }
            target(ax + offset, kR, with_alpha(theme.target_left, 220), theme.text);
            break;
        }
        case 5:  // 3D: противник выходит из-за угла и уходит (D-58)
        case 9: {  // префайр (D-67) — с меткой на углу, откуда выйдет
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_far);
            c.fill_rect(ax - 110, ay + 34, ax + 110, ay + 60, theme.scene_floor);
            const double cycle = timer_mod(2400) / 2400;
            const double out = cycle < 0.2   ? cycle / 0.2
                               : cycle < 0.6 ? 1.0
                               : cycle < 0.8 ? 1.0 - (cycle - 0.6) / 0.2
                                             : 0.0;
            const int ex = ax + 40 - round_int(32 * out);
            c.fill_rect(ex - 8, ay - 8, ex + 8, ay + 40, theme.enemy);
            c.fill_circle(ex, ay - 15, 7, theme.enemy);
            c.fill_rect(ax - 110, ay - 60, ax - 25, ay + 60, theme.scene_wall);
            c.fill_rect(ax + 25, ay - 60, ax + 110, ay + 60, theme.scene_wall);
            if (kind == 9)
                c.line(ax + 25, ay - 24, ax + 25, ay - 6, {.color = theme.prefire, .width = 4});
            cross(ax, ay, theme.text);
            break;
        }
        case 8: {  // 3D: два прохода — противник выходит то из левого, то из
                   // правого (D-66)
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_far);
            c.fill_rect(ax - 110, ay + 34, ax + 110, ay + 60, theme.scene_floor);
            const long long round = timer / 2400;
            const int door = round % 2 == 0 ? -1 : 1;
            const double cycle = timer_mod(2400) / 2400;
            const double out = cycle < 0.2   ? cycle / 0.2
                               : cycle < 0.6 ? 1.0
                               : cycle < 0.8 ? 1.0 - (cycle - 0.6) / 0.2
                                             : 0.0;
            // Из-за внешнего края прохода — к его середине.
            const int ex = ax + door * (80 - round_int(28 * out));
            c.fill_rect(ex - 7, ay - 6, ex + 7, ay + 38, theme.enemy);
            c.fill_circle(ex, ay - 12, 6, theme.enemy);
            c.fill_rect(ax - 110, ay - 60, ax - 70, ay + 60, theme.scene_wall);
            c.fill_rect(ax - 34, ay - 60, ax + 34, ay + 60, theme.scene_wall);
            c.fill_rect(ax + 70, ay - 60, ax + 110, ay + 60, theme.scene_wall);
            cross(ax, ay, theme.text);
            break;
        }
        case 10: {  // 3D: перебежка — от ящика к ящику через открытое место (D-66)
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_far);
            c.fill_rect(ax - 110, ay + 4, ax + 110, ay + 60, theme.scene_floor);
            // Туда и обратно: за ящиком — пауза, через открытое — бегом.
            const double cycle = timer_mod(3000) / 3000;
            const double run = cycle < 0.15 ? 0.0 : cycle < 0.5 ? (cycle - 0.15) / 0.35 : 1.0;
            const bool back = timer % 6000 >= 3000;
            const double along = back ? 1.0 - run : run;
            const int ex = ax - 70 + round_int(140 * along);
            c.fill_rect(ex - 6, ay + 4, ex + 6, ay + 38, theme.enemy);
            c.fill_circle(ex, ay - 2, 6, theme.enemy);
            for (const int bx : {-70, 70})
                c.fill_rect(ax + bx - 22, ay - 14, ax + bx + 22, ay + 40, theme.scene_wall);
            cross(ax, ay, theme.text);
            break;
        }
        case 11: {  // 3D: волна — трое выходят разом и падают по одному (D-103)
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_far);
            c.fill_rect(ax - 110, ay + 4, ax + 110, ay + 60, theme.scene_floor);
            constexpr std::array<int, 3> kBoxes{-70, 0, 70};
            const double cycle = timer_mod(3000) / 3000;
            const double out = cycle < 0.15 ? cycle / 0.15 : 1.0;
            for (std::size_t i = 0; i < kBoxes.size(); ++i) {
                // Снят по очереди: каждый следующий — позже.
                if (cycle > 0.35 + 0.15 * static_cast<double>(i)) continue;
                const int ex = ax + kBoxes.at(i) + round_int(30 * out);
                c.fill_rect(ex - 6, ay + 4, ex + 6, ay + 38, theme.enemy);
                c.fill_circle(ex, ay - 2, 6, theme.enemy);
            }
            for (const int bx : kBoxes)
                c.fill_rect(ax + bx - 18, ay - 4, ax + bx + 18, ay + 40, theme.scene_wall);
            cross(ax, ay, theme.text);
            break;
        }
        case 12: {  // 3D: круг сверху — шаги сбоку или сзади, выход и разворот
                    // к нему (D-103)
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_floor);
            // Каждый заход — на 135° дальше прежнего: взгляд — от прежнего
            // противника к новому.
            const long long round = timer / 3000;
            const double cycle = timer_mod(3000) / 3000;
            const double from = static_cast<double>(round % 8) * 135.0;
            const double turn = cycle < 0.3 ? 0.0 : cycle < 0.6 ? (cycle - 0.3) / 0.3 : 1.0;
            const double yaw = (from + 135.0 * turn) * std::numbers::pi / 180.0;
            const double to = (from + 135.0) * std::numbers::pi / 180.0;
            const auto at = [&](double a, double r) {
                return IntPoint{ax + round_int(r * std::sin(a)), ay - round_int(r * std::cos(a))};
            };
            // Поле зрения — 90°.
            const std::array<IntPoint, 3> cone{
                {{ax, ay}, at(yaw - std::numbers::pi / 4, 56), at(yaw + std::numbers::pi / 4, 56)}};
            c.fill_polygon(cone, with_alpha(theme.text, 40));
            for (int i = 0; i < 8; ++i) {
                const IntPoint b = at(i * std::numbers::pi / 4, 38);
                c.fill_rect(b.x - 6, b.y - 6, b.x + 6, b.y + 6, theme.scene_wall);
            }
            // Шаги — до выхода; снят — когда взгляд на нём.
            if (cycle < 0.2)
                for (const double r : {50.0, 56.0}) {
                    const IntPoint p = at(to + 0.12, r);
                    c.fill_circle(p.x, p.y, 2, with_alpha(theme.cue, 200));
                }
            if (cycle >= 0.2 && cycle < 0.7) {
                const IntPoint e = at(to + (cycle < 0.3 ? 0.4 * (cycle - 0.2) / 0.1 : 0.4), 46);
                c.fill_circle(e.x, e.y, 5, theme.enemy);
            }
            c.fill_circle(ax, ay, 4, theme.text);
            break;
        }
        case 13: {  // 3D: стрейф — бегает вправо-влево, прицел держится на нём
                    // (D-103)
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_far);
            c.fill_rect(ax - 110, ay + 4, ax + 110, ay + 60, theme.scene_floor);
            // Изломами: развороты через неравные доли круга, прицел — с
            // запаздыванием.
            const auto run_x = [&](long long at) {
                constexpr std::array<double, 6> kKnots{0.0, 0.8, 0.3, 1.0, 0.1, 0.6};
                const double phase = static_cast<double>(at % 3600) / 600.0;
                const auto i = static_cast<std::size_t>(phase);
                const double a = kKnots.at(i);
                const double b = kKnots.at((i + 1) % kKnots.size());
                return ax - 30 + round_int(90 * (a + (b - a) * (phase - std::floor(phase))));
            };
            const int ex = run_x(timer);
            c.fill_rect(ex - 6, ay + 4, ex + 6, ay + 38, theme.enemy);
            c.fill_circle(ex, ay - 2, 6, theme.enemy);
            c.fill_rect(ax - 92, ay - 14, ax - 48, ay + 40, theme.scene_wall);
            cross(run_x(timer - 120), ay + 10, theme.text);
            break;
        }
        case 14: {  // 3D: здание — противник выглядывает из окна то одного, то
                    // другого этажа (D-103)
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_far);
            c.fill_rect(ax - 110, ay - 60, ax + 110, ay + 60, theme.scene_wall);
            const long long round = timer / 2400;
            const auto level = static_cast<int>(round % 3);
            const auto window = static_cast<int>((round * 2) % 3);
            const double cycle = timer_mod(2400) / 2400;
            const double out = cycle < 0.2   ? cycle / 0.2
                               : cycle < 0.6 ? 1.0
                               : cycle < 0.8 ? 1.0 - (cycle - 0.6) / 0.2
                                             : 0.0;
            // Окна: три этажа по три; противник — в своём, из-за левого края.
            for (int f = 0; f < 3; ++f)
                for (int w = 0; w < 3; ++w) {
                    const int wx = ax - 70 + w * 70;
                    const int wy = ay + 38 - f * 38;
                    c.fill_rect(wx - 16, wy - 26, wx + 16, wy, theme.scene_far);
                    if (f != level || w != window) continue;
                    const int ex = wx - 22 + round_int(18 * out);
                    c.fill_rect(ex - 5, wy - 16, ex + 5, wy, theme.enemy);
                    c.fill_circle(ex, wy - 21, 5, theme.enemy);
                    c.fill_rect(wx - 26, wy - 26, wx - 16, wy, theme.scene_wall);
                }
            cross(ax, ay, theme.text);
            break;
        }
        case 6: {  // 3D: противник выходит из-за ящика — по очереди ближнего,
                   // дальнего и среднего (D-61)
            c.fill_round_rect(ax - 110, ay - 60, ax + 110, ay + 60, 8, 8, theme.scene_far);
            c.fill_rect(ax - 110, ay + 4, ax + 110, ay + 60, theme.scene_floor);
            struct Box2 {
                int x;       // середина ящика
                int bottom;  // низ ящика
                int half;    // половина ширины; высота — так же
            };
            constexpr std::array<Box2, 3> kBoxes{{{-62, 52, 24}, {8, 18, 9}, {62, 32, 15}}};
            const long long round = timer / 2400;
            const auto& box = kBoxes.at(static_cast<std::size_t>(round % 3));
            const double cycle = timer_mod(2400) / 2400;
            const double out = cycle < 0.2   ? cycle / 0.2
                               : cycle < 0.6 ? 1.0
                               : cycle < 0.8 ? 1.0 - (cycle - 0.6) / 0.2
                                             : 0.0;
            // Противник — того же масштаба, что ящик, и ниже его: за ящиком
            // не виден.
            const double k = box.half / 24.0;
            const int ex = ax + box.x + round_int((box.half + 8 * k) * out);
            const int foot = ay + box.bottom;
            const int body_top = foot - round_int(32 * k);
            c.fill_rect(ex - round_int(7 * k), body_top, ex + round_int(7 * k), foot, theme.enemy);
            c.fill_circle(ex, body_top - round_int(6 * k), std::max(2, round_int(6 * k)),
                          theme.enemy);
            for (const Box2& b : kBoxes)
                c.fill_rect(ax + b.x - b.half, ay + b.bottom - 2 * b.half, ax + b.x + b.half,
                            ay + b.bottom, theme.scene_wall);
            cross(ax, ay, theme.text);
            break;
        }
        default: {  // мелькание
            const double flick = timer_mod(500) / 500;
            if (flick < 0.25) {
                const int r = round_int(45 * (1 - flick / 0.25));
                const int alpha = round_int(255 * (1 - flick / 0.25));
                target(ax, r, with_alpha(theme.target_left, alpha), with_alpha(theme.text, alpha));
            }
            break;
        }
    }
}

// Фильтр над списком (D-102); подходящих — без «Нового сценария» и «+ Из
// каталога».
void render_filter(Canvas& c, const core::Theme& theme, const core::Menu& menu) {
    filter_bar(c, theme, core::kMenuFilter, menu.list_filter(), "все сценарии",
               static_cast<int>(menu.list_items().size()) - 2, menu.pins());
}

// Закреплённые (D-65, D-109): строки появляются каскадом; выбранная —
// плотнее и в рамке, под курсором — чуть светлее, ни одна не сдвигается
// (D-70); цвет — по виду замера (preset_like), у «Нового сценария» и «+ Из
// каталога» (D-105) — свой; слева — метка сложности (D-102), справа «★» —
// страница, «✎» у своего — редактор сценария. Строки — подходящие фильтру
// (Menu::list_items).
void render_list(Canvas& c, const core::Theme& theme, const core::Menu& menu,
                 core::Nanoseconds since) {
    const int scenarios = menu.pins();
    const std::vector<int> items = menu.list_items();
    const int first = menu.list_scroll();
    const int selected = menu.selected();
    const int rows = std::min(core::kMenuRows, static_cast<int>(items.size()) - first);
    for (int i = 0; i < rows; ++i) {
        const int index = first + i;
        const int at = items.at(static_cast<std::size_t>(index));
        const core::Scenario* s = menu.row_scenario(at);
        const bool add = s == nullptr;
        const int entry = round_int(255 * core::menu_row_entry(i, since));
        const Rect b = core::menu_row(i, since);
        const bool chosen = selected == at;
        const int base = (chosen ? 255 : menu.hovered() == at ? 170 : 120) * entry / 255;
        const core::Rgba button = add ? theme.custom
                                      : theme.presets.at(static_cast<std::size_t>(
                                            core::preset_like(core::main_options(*s))));
        c.fill_round_rect(b, 8, 8, with_alpha(button, base));
        // Выбранная — заливка дважды, вдвое плотнее, и рамка по краю
        // строки: место строк прежнее.
        if (chosen) {
            c.fill_round_rect(b, 8, 8, with_alpha(button, base));
            c.stroke_round_rect(b, 8, 8, {.color = with_alpha(theme.text, entry), .width = 2});
        }
        // Имя — посередине строки, длинное — с «…»: справа — место «★» и
        // «✎».
        const std::string name =
            add ? core::trf("+ {}", core::tr(at == scenarios ? "Новый сценарий" : "Из каталога"))
                : fit_text(c, core::scenario_title(*s), core::kButtonW - 120, kTextBold);
        const int tw = c.text_width(name, kTextBold);
        c.text(b.x1 + (core::kButtonW - tw) / 2, b.y1 + (core::kButtonH - 16) / 2, name, kTextBold,
               with_alpha(theme.text, entry));
        if (!add) {
            difficulty_mark(c, theme, b.x1 + 6, (b.y1 + b.y2) / 2, s->about.difficulty, entry);
            // Значок выше строки в 17 px: рамка надписи — на строку шрифта.
            const auto icon_box = [](Rect r) { return Rect{r.x1, r.y1 - 2, r.x2, r.y2 + 2}; };
            const core::Rgba icon = with_alpha(theme.text, chosen ? entry : entry / 2);
            c.text_centered(icon_box(core::menu_row_page(i, since)), "★", kText, icon);
            // Предустановленный не правится — копией (D-109).
            if (s->id > 0)
                c.text_centered(icon_box(core::menu_row_edit(i, since)), "✎", kText, icon);
        }
    }
    list_bar(c, theme, core::menu_track(), first, core::kMenuRows, static_cast<int>(items.size()));
    render_filter(c, theme, menu);
}

// «Конструктор» (D-109) — под списком, вне прокрутки, своего вида: рамка
// акцентом и жирная подпись; под курсором — заливка плотнее.
void render_studio_button(Canvas& c, const core::Theme& theme, core::Vec2 mouse) {
    const Rect r = core::kMenuStudio;
    c.fill_round_rect(r, 4, 4, faded(theme.accent, r.contains(mouse) ? 0.45 : 0.2));
    c.stroke_round_rect(r, 4, 4, {.color = theme.accent});
    // Кнопка в 17 px ниже строки шрифта: рамка надписи — на строку шрифта.
    c.text_centered(Rect{r.x1, r.y1 - 2, r.x2, r.y2 + 2}, core::tr("Конструктор"), kTextBold,
                    theme.text);
}

// Меню строки правой кнопкой (D-109): пункты столбиком у курсора, бледный —
// недоступен, под курсором — подсвечен.
void render_row_menu(Canvas& c, const core::Theme& theme, const core::Menu& menu,
                     core::Vec2 mouse) {
    const std::optional<core::Menu::RowMenu>& m = menu.row_menu();
    if (!m) return;
    const Rect f = core::row_menu_frame(m->at);
    c.fill_rect(f.x1, f.y1, f.x2, f.y2, theme.background);
    c.fill_rect(f.x1, f.y1, f.x2, f.y2, theme.panel);
    for (int i = 0; i < core::kRowCommands; ++i) {
        const auto command = static_cast<core::RowCommand>(i);
        const Rect r = core::row_menu_item(m->at, i);
        const bool enabled = menu.row_command_enabled(command);
        if (enabled && r.contains(mouse)) c.fill_rect(r.x1, r.y1, r.x2, r.y2, theme.control);
        c.text_left(r.x1 + 10, r.y1, r.x2 - 6, r.y2, core::row_command_label(command), kText,
                    enabled ? theme.text : theme.text_dim);
    }
    c.stroke_round_rect(f, 1, 1, {.color = theme.panel_border});
}

// Описание выбранного: сценария или «Нового сценария».
void render_description(Canvas& c, const core::Theme& theme, const core::Menu& menu) {
    const Rect& d = core::kDescription;
    c.fill_round_rect(d, 8, 8, theme.row);
    const core::Scenario* s = menu.row_scenario(menu.selected());
    // Описание игрока (D-102) — вместо описания из опций; пустое — оно.
    const std::string description =
        s == nullptr ? std::string(core::tr("Свой сценарий: мастер — шесть вопросов и замер "
                                            "справа. Щелчок — мастер."))
        : s->about.description.empty() ? core::scenario_description(*s)
                                       : s->about.description;
    // Перенос — по мере строк шрифта (D-43): у Condensed знаки разной ширины.
    // Длинное описание игрока не влезает — последняя строка с «…»: целиком
    // оно на странице сценария.
    const int width = d.x2 - 10 - (d.x1 + 12);
    std::vector<std::string> lines = c.wrap(description, kText, width);
    const auto fit = static_cast<std::size_t>((d.y2 - d.y1 - 12) / c.line_height(kText));
    if (lines.size() <= fit) {
        c.text_left(d.x1 + 12, d.y1 + 6, d.x2 - 10, d.y2 - 6, description, kText, theme.text);
        return;
    }
    lines.resize(fit);
    lines.back() = fit_text(c, lines.back() + " …", width);
    for (std::size_t n = 0; n < lines.size(); ++n)
        c.text(d.x1 + 12, d.y1 + 6 + static_cast<int>(n) * c.line_height(kText), lines[n], kText,
               theme.text);
}

void render_graph(Canvas& c, const core::Theme& theme, const core::Profile& profile,
                  const core::MeasureOptions& options) {
    // График: главная мера последних замеров выбранного сценария (D-38).
    const std::vector<double> recent = core::recent_primary(
        profile.runs, options, static_cast<std::size_t>(profile.settings.average_runs));
    constexpr int kGraphX = 50;
    constexpr int kGraphY = core::kDescription.y2 + 8;  // под описанием сценария
    constexpr int kGraphW = kW - 100;
    constexpr int kGraphH = kH - 110 - kGraphY;
    // Реакция — до 1000 мс, удержание (D-103) — до 100 %.
    const core::Primary kind = core::primary_of(options);
    double top = kind == core::Primary::Hold ? 100.0 : 1000.0;
    if (kind == core::Primary::Score) {
        // Очки: шкала до ближайшего «круглого» числа над лучшим замером.
        const double most = recent.empty() ? 0.0 : *std::max_element(recent.begin(), recent.end());
        for (const double step : {100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 50000.0}) {
            top = step;
            if (most <= step) break;
        }
    }
    c.fill_round_rect(kGraphX, kGraphY, kGraphX + kGraphW, kGraphY + kGraphH, 8, 8, theme.graph);
    for (int i = 0; i <= 5; ++i) {
        const double value = top * i / 5;
        const int y = kGraphY + kGraphH - round_int(value * kGraphH / top);
        c.line(kGraphX, y, kGraphX + kGraphW, y, {.color = theme.grid});
        c.text_centered(kGraphX - 50, y - 11, kGraphX - 5, y + 11, std::format("{:.0f}", value),
                        kText, theme.text_dim);
    }
    if (recent.empty()) {
        c.text_centered(kGraphX, kGraphY, kGraphX + kGraphW, kGraphY + kGraphH,
                        core::tr("Пока нет замеров этого сценария"), kText, theme.text_dim);
    } else {
        const auto count = static_cast<int>(recent.size());
        std::vector<IntPoint> pts;
        for (int i = 0; i < count; ++i) {
            const double v = std::min(recent[static_cast<std::size_t>(i)], top);
            pts.push_back(
                {kGraphX + (count > 1 ? round_int(static_cast<double>(i) * kGraphW / (count - 1))
                                      : kGraphW / 2),
                 kGraphY + kGraphH - round_int(v * kGraphH / top)});
        }
        if (count >= 2)
            draw_smooth_curve(c, pts, {.color = theme.accent, .width = 2});
        else
            c.fill_circle(pts[0].x, pts[0].y, 4, theme.accent);
    }
}

// Рекорд и среднее за N выбранного сценария, кнопки внизу, «Эффекты».
void render_bottom(Canvas& c, const core::Theme& theme, const core::Profile& profile,
                   const core::MeasureOptions& options, int profile_number) {
    // Рекорд и среднее за N выбранного сценария — по его параметрам (D-38).
    const int n = profile.settings.average_runs;
    const core::ComboStats st = core::combo_stats(profile.runs, options, n);
    constexpr int kBottomY = kH - 50;
    constexpr int kCol = kW / 3;
    const std::string_view measure = primary_name(options);
    const std::string best =
        st.best ? primary_text(options, core::primary_value(profile.runs.at(*st.best).summary))
                : "—";
    const std::string average =
        st.average.primary ? primary_text(options, *st.average.primary) : "—";
    const int average_runs = st.average.runs > 0 ? st.average.runs : n;
    const std::array<std::string, 3> stats{
        core::trf("Рекорд ({}): {}", measure, best),
        core::trf("Среднее за {}: {}", average_runs, average),
        core::trf("Замеров сценария: {}", st.runs),
    };
    for (int i = 0; i < 3; ++i)
        c.pair_centered(kCol * i, kBottomY - 11, i == 2 ? kW : kCol * (i + 1), kBottomY + 11,
                        stats.at(static_cast<std::size_t>(i)), kText, theme.label, theme.text);

    // Кнопки внизу (DrawMiniButton).
    const std::array<std::string, 6> labels{
        std::string(core::tr("Справка")),        std::string(core::tr("Настройки")),
        std::string(core::tr("Награды")),        std::string(core::tr("История")),
        core::trf("Профиль {}", profile_number), std::string(core::tr("Здоровье"))};
    for (std::size_t i = 0; i < core::kMiniButtons.size(); ++i) {
        const Rect b = core::mini_button(core::kMiniButtons.at(i));
        c.stroke_round_rect(b, 10, 10, {.color = faded(theme.text, 0.8)});
        c.text_centered(b, labels.at(i), kText, theme.text_dim);
    }
    c.text_centered(kW - 200, kH - 30, kW - 10, kH - 8,
                    core::tr(profile.settings.menu_effects ? "Эффекты: ON" : "Эффекты: OFF"), kText,
                    theme.text_dim);
}

}  // namespace

void draw_smooth_curve(Canvas& c, std::span<const IntPoint> pts, Pen pen) {
    const std::size_t n = pts.size();
    if (n < 2) return;
    if (n == 2) {
        c.line(pts[0].x, pts[0].y, pts[1].x, pts[1].y, pen);
        return;
    }
    // Кривые всех отрезков — одним вызовом отрисовки (D-69).
    c.begin_batch();
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const IntPoint p0 = pts[i];
        const IntPoint p1 = pts[i + 1];
        // Касательные; деление целых — с отбрасыванием, как div образца.
        const IntPoint t0 =
            i == 0 ? IntPoint{p1.x - p0.x, p1.y - p0.y}
                   : IntPoint{(pts[i + 1].x - pts[i - 1].x) / 2, (pts[i + 1].y - pts[i - 1].y) / 2};
        const IntPoint t1 =
            i == n - 2 ? IntPoint{p1.x - p0.x, p1.y - p0.y}
                       : IntPoint{(pts[i + 2].x - pts[i].x) / 2, (pts[i + 2].y - pts[i].y) / 2};
        bezier(c, p0, {p0.x + t0.x / 3, p0.y + t0.y / 3}, {p1.x - t1.x / 3, p1.y - t1.y / 3}, p1,
               pen);
    }
    c.end_batch();
}

void MenuView::enter(core::Random& rng, core::Nanoseconds now) {
    particles_.init(rng);
    last_ = now;
}

void MenuView::update(core::Nanoseconds now, const core::Menu& menu, const core::Theme& theme) {
    preview_.update(menu, theme, now);
    // Как MenuAnimTimer образца: часы назад или долгая пауза между кадрами —
    // один кадр.
    core::Nanoseconds dt = now >= last_ ? now - last_ : core::ms(16);
    last_ = now;
    if (dt > core::ms(200)) dt = core::ms(16);
    anim_ms_ += core::to_ms(dt);
    particles_.update(dt);
}

void MenuView::render_particles(Canvas& c, const core::Theme& theme, const core::Profile& profile,
                                core::Vec2 mouse) const {
    // Эффекты меню выключены — ни частиц, ни связей, ни линий к курсору (D-47).
    if (!profile.settings.menu_effects) return;
    const auto& items = particles_.items();
    // Связь — только ближе limit: дальние отсеиваются без корня; ближним —
    // то же расстояние, что и прежде (hypot), и та же прозрачность (D-69).
    const auto link = [](double dx, double dy, double limit) -> std::optional<int> {
        if (dx * dx + dy * dy > limit * limit * (1.0 + 1e-9)) return std::nullopt;
        return core::link_alpha(std::hypot(dx, dy), limit);
    };
    // Связи и точки — одним вызовом отрисовки, в прежнем порядке (AUD-39).
    c.begin_batch();
    for (const core::Particle& p : items) {
        if (const auto alpha = link(p.x - mouse.x, p.y - mouse.y, core::kCursorLink))
            c.line(round_int(p.x), round_int(p.y), round_int(mouse.x), round_int(mouse.y),
                   {.color = with_alpha(theme.particles, *alpha)});
    }
    for (std::size_t i = 0; i + 1 < items.size(); ++i) {
        for (std::size_t j = i + 1; j < items.size(); ++j) {
            if (const auto alpha =
                    link(items[i].x - items[j].x, items[i].y - items[j].y, core::kParticleLink))
                c.line(round_int(items[i].x), round_int(items[i].y), round_int(items[j].x),
                       round_int(items[j].y), {.color = with_alpha(theme.particles, *alpha)});
        }
    }
    for (const core::Particle& p : items)
        c.fill_circle(round_int(p.x), round_int(p.y), 3, faded(theme.particles, 60.0 / 255));
    c.end_batch();
}

void MenuView::render_plate(Canvas& c, const core::Theme& theme, std::string_view title, int kind,
                            std::string_view record, core::Vec2 mouse) const {
    const Rect& plate = core::kPlate;
    const int x = plate.x1;
    const int y = plate.y1;
    const int w = plate.x2 - plate.x1;
    const int h = plate.y2 - plate.y1;
    const auto timer = static_cast<long long>(anim_ms_);

    // Наведённая плашка пульсирует с периодом 1,5 с.
    int bg_alpha = 45;
    if (plate.contains(mouse)) {
        const double pulse =
            0.5 + 0.5 * std::sin(static_cast<double>(timer % 1500) / 1500.0 * 2 * std::numbers::pi);
        bg_alpha = round_int(45 + 30 * pulse);
    }
    // Прозрачность темы — у плашки без курсора, под курсором — плотнее, до
    // 5/3 её (faded плотнее темы не делает).
    c.fill_round_rect(plate, 12, 12,
                      with_alpha(theme.plate, round_int(theme.plate.a * bg_alpha / 45.0)));
    // Имя игрока бывает длинным — с «…».
    const std::string shown = fit_text(c, title, w - 24, kTitleBold);
    c.text(x + (w - c.text_width(shown, kTitleBold)) / 2, y + 14, shown, kTitleBold, theme.text);

    // Превью — над строкой рекорда (core::plate_record): у 3D оно ±60 px.
    render_preview(c, theme, kind, x + w / 2, y + h / 2 + 2, static_cast<long long>(anim_ms_));

    // Рекорд — щелчок открывает страницу сценария (D-90); под курсором —
    // плотнее.
    if (!record.empty()) {
        const Rect r = core::plate_record();
        c.fill_round_rect(r, 8, 8, faded(theme.row, r.contains(mouse) ? 1.0 : 0.6));
        c.text_centered(r, fit_text(c, record, r.x2 - r.x1 - 12), kText, theme.gold);
    }

    const std::string_view hint = core::tr("Кликни для старта");
    c.text(x + (w - c.text_width(hint, kText)) / 2, y + h - 24, hint, kText, theme.text);
}

void MenuView::render(Canvas& c, Toasts& toasts, const core::Theme& theme, const core::Menu& menu,
                      const core::Profile& profile, const PlayerFiles& files, core::Vec2 mouse,
                      core::Nanoseconds now) {
    // «Конструктор» (D-110) — во всё окно, вместо меню.
    if (menu.panel() == core::Panel::Studio) {
        const core::StudioLists& lists = menu.studio().lists();
        const core::ScenarioReplays doomed =
            lists.delete_armed() ? files.replays_of(lists.selected()) : core::ScenarioReplays{};
        render_studio(c, theme, menu.studio(), menu.ai(), doomed, preview_, mouse, now);
        toasts.render(c, theme, now, menu.studio().area().x2);
        return;
    }
    c.clear(theme.background);
    render_particles(c, theme, profile, mouse);
    // Выбранный сценарий или «Новый сценарий» — его опции по умолчанию.
    const core::Scenario* chosen = menu.row_scenario(menu.selected());
    const core::MeasureOptions options = menu.selected_options();
    const std::string title =
        chosen != nullptr ? core::scenario_title(*chosen) : std::string(core::tr("Новый сценарий"));
    // Рекорд выбранного сценария на плашке (D-90); у «Нового сценария» — нет.
    std::string record;
    if (chosen != nullptr) {
        const core::ComboStats st =
            core::combo_stats(profile.runs, options, profile.settings.average_runs);
        record = st.best ? core::trf("★ Рекорд: {}",
                                     primary_text(options, core::primary_value(
                                                               profile.runs.at(*st.best).summary)))
                         : std::string(core::tr("★ Рекорда пока нет"));
    }
    render_plate(c, theme, title, core::preset_like(options), record, mouse);
    render_list(c, theme, menu, now - std::min(now, menu.entered_at()));
    render_studio_button(c, theme, mouse);
    render_description(c, theme, menu);
    render_graph(c, theme, profile, options);
    render_bottom(c, theme, profile, options, menu.profile_number());

    switch (menu.panel()) {
        case core::Panel::Help: render_help(c, theme, menu.help_scroll()); break;
        case core::Panel::Settings:
            render_settings(c, theme, profile, files.folder(), files.current_hardware());
            break;
        case core::Panel::Scenario: render_page(c, theme, profile, files, menu); break;
        case core::Panel::Achievements: render_achievements(c, theme, profile); break;
        case core::Panel::History:
            render_history(c, theme, profile, files, core::runs_file_name(menu.profile_number()),
                           menu.history_sets(), menu.history_scroll());
            break;
        case core::Panel::Profiles: render_profiles(c, theme, menu.profile_number()); break;
        case core::Panel::Wizard:
            render_wizard(c, theme, menu);
            preview_.render(c, theme, core::wizard_preview(), now);
            break;
        case core::Panel::ThemeEditor: render_theme_editor(c, theme, menu.theme_editor()); break;
        case core::Panel::Calibration: render_calibration(c, theme, menu); break;
        case core::Panel::Health: render_health(c, theme, profile, menu); break;
        case core::Panel::HealthSurvey: render_survey(c, theme, menu); break;
        case core::Panel::Studio:
        case core::Panel::None: break;
    }
    render_row_menu(c, theme, menu, mouse);
    if (menu.series_asked()) render_series_plate(c, theme);
    if (menu.tutorial_shown()) render_tutorial(c, theme, menu.tutorial_step());
    if (menu.quit_asked()) render_quit(c, theme);
    // Уведомления — поверх панелей: ответ на действие в панели виден (AUD-33).
    toasts.render(c, theme, now);
}

}  // namespace aim::app
