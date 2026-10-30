#include "app/wizard_preview.h"

#include "app/game_view.h"
#include "core/catalog.h"
#include "core/lang.h"
#include "core/rounding.h"

namespace aim::app {

namespace {

// Курсор бота на поле: у 2D системного курсора в показе нет — кружок с
// перекрестием.
void bot_cursor(Canvas& c, const core::Theme& th, core::Vec2 at) {
    const int x = core::round_half_even(at.x);
    const int y = core::round_half_even(at.y);
    // Показ — втрое меньше поля: перекрестие крупнее обычного.
    constexpr int kArm = 30;
    const Pen pen{.color = th.text, .width = 5};
    c.line(x - kArm, y, x + kArm, y, pen);
    c.line(x, y - kArm, x, y + kArm, pen);
    c.stroke_circle(x, y, kArm / 2, pen);
}

}  // namespace

WizardPreview::WizardPreview() : rng_(kPreviewSeed) {}

void WizardPreview::update(const core::Menu& menu, const core::Theme& theme,
                           core::Nanoseconds now) {
    // Мастер — опции шага, каталог (D-105) — первый этап выбранной записи,
    // окно «Предпросмотр» «Конструктора» (D-110) — его опции, пока оно на
    // виду.
    std::optional<core::MeasureOptions> shown;
    switch (menu.panel()) {
        case core::Panel::Wizard: shown = menu.wizard().preview(); break;
        case core::Panel::Catalog:
            shown = core::first_stage_preview(
                menu.catalog().at(static_cast<std::size_t>(menu.catalog_entry())));
            break;
        case core::Panel::Studio:
            if (menu.studio().content_of(core::DockWindow::Preview))
                shown = menu.studio().preview_options();
            break;
        default: break;
    }
    if (!shown) {
        demo_.reset();
        return;
    }
    const core::MeasureOptions want = core::normalized(*shown);
    if (!demo_ || demo_->options() != want) {
        demo_.emplace(want, kPreviewSeed, now);
        effects_.clear();
        trail_.clear();
    }
    const int games = demo_->games();
    const std::vector<core::GameEvent> events = demo_->update(now);
    // Новый замер показа — эффекты прежнего гаснут.
    if (demo_->games() != games) {
        effects_.clear();
        trail_.clear();
    }
    const core::Game& g = demo_->game();
    for (const core::GameEvent& e : events)
        show_event(effects_, e, g.options().stimulus, g.field(), theme, rng_, now);
    if (g.options().stimulus == core::Stimulus::Target)
        trail_.add(core::round_half_even(demo_->cursor().x),
                   core::round_half_even(demo_->cursor().y));
}

void WizardPreview::render(Canvas& c, const core::Theme& th, const core::Rect& r,
                           core::Nanoseconds now) {
    if (demo_ && c.begin_field(demo_->game().field())) {
        const core::Game& g = demo_->game();
        render_game(c, th, g, effects_, trail_, 0, now, false);
        if (g.options().stimulus == core::Stimulus::Target) bot_cursor(c, th, demo_->cursor());
        c.end_field(r);
    } else {
        c.fill_rect(r.x1, r.y1, r.x2, r.y2, th.background);
        c.text_centered(r, core::tr("Предпросмотра нет"), kText, th.text_dim);
    }
    c.stroke_round_rect(r, 4, 4, {.color = th.panel_border});
}

}  // namespace aim::app
