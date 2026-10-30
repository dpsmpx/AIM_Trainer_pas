#include "app/studio_view.h"

#include <string>

#include "app/panels_view.h"
#include "core/dock.h"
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

void render_pane(Canvas& c, const core::Theme& th, const core::DockPane& p, bool focused,
                 core::Vec2 mouse) {
    c.fill_rect(p.frame.x1, p.frame.y1, p.frame.x2, p.frame.y2, th.panel);
    c.fill_rect(p.title.x1, p.title.y1, p.title.x2, p.title.y2, th.row);
    c.stroke_round_rect(p.frame, 1, 1, {.color = focused ? th.accent : th.panel_border});
    const int x1 = p.title.x1 + kTitlePad;
    const int x2 = p.collapse.x1 - 2;
    c.text_left(x1, p.title.y1, x2, p.title.y2,
                fit_text(c, core::dock_title(p.window), x2 - x1, kTextBold), kTextBold,
                focused ? th.text : th.label);
    c.text_centered(p.collapse, "—", kText, p.collapse.contains(mouse) ? th.text : th.text_dim);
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
        render_pane(c, th, p, screen.focus() == p.window, mouse);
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
