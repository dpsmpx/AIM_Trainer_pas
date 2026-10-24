#include "core/demo.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>

#include "core/peek.h"

namespace aim::core {

namespace {

// Разница углов в (−180, 180]: поворот кратчайшим путём.
double angle_delta(double from, double to) {
    double d = std::fmod(to - from, 360.0);
    if (d > 180.0) d -= 360.0;
    if (d <= -180.0) d += 360.0;
    return d;
}

}  // namespace

Demo::Demo(const MeasureOptions& options, std::uint64_t seed, Nanoseconds start, Field field)
    : options_(normalized(options)), field_(field), rng_(seed) {
    restart(start);
}

void Demo::restart(Nanoseconds now) {
    game_ = std::make_unique<Game>(options_, rng_, now, field_);
    started_ = now;
    last_ = now;
    last_click_ = 0;
    over_at_.reset();
    lit_at_.reset();
    ++games_;
    if (game_->peek_stimulus()) {
        const View v = game_->view();
        cursor_ = {v.yaw, v.pitch};
    } else {
        cursor_ = {field_.w / 2.0, field_.h / 2.0};
    }
}

std::vector<GameEvent> Demo::update(Nanoseconds now) {
    if (now < last_) return {};
    if (game_->over()) {
        if (!over_at_) over_at_ = now;
        if (now - *over_at_ < kDemoRestart) return {};
        restart(now);
    } else if (now - started_ >= kDemoLength) {
        restart(now);
    }
    const Nanoseconds dt = now - last_;
    last_ = now;
    play(now, dt);
    game_->update(now, cursor_);
    game_->frame_presented(now, now);
    return game_->take_events();
}

void Demo::click(MouseButton button, Nanoseconds now) {
    game_->click(button, cursor_, now);
    last_click_ = now;
}

void Demo::play(Nanoseconds now, Nanoseconds dt) {
    // Доля пути до цели за кадр: курсор догоняет, а не прыгает.
    const double pull = 1.0 - std::exp(-to_ms(dt) / to_ms(kDemoAim));
    if (game_->signal_stimulus()) {
        play_signal(now);
    } else if (game_->peek_stimulus()) {
        play_peek(now, pull);
    } else {
        play_flat(now, pull);
    }
}

void Demo::play_signal(Nanoseconds now) {
    Game& g = *game_;
    // Тон — без звука: подан и «выведен» сразу.
    if (g.sound_stimulus() && g.tone_due(now)) {
        g.tone_played(now);
        g.tone_output(now, now);
        lit_at_ = now;
    }
    if (g.screen_stimulus()) {
        if (!g.signal_lit(now)) {
            lit_at_.reset();
        } else if (!lit_at_) {
            lit_at_ = now;
        }
    }
    if (!lit_at_ || now - *lit_at_ < kDemoReaction || now - last_click_ < kDemoClickGap) return;
    const bool by_color = g.screen_stimulus() && g.options().choice != Buttons::Left;
    click(by_color ? button_of_color(g.signal_color()) : MouseButton::Left, now);
    lit_at_.reset();
}

void Demo::play_flat(Nanoseconds now, double pull) {
    const Game& g = *game_;
    // Цель — та, что показана раньше всех: её время уходит первым.
    const Target* aim = nullptr;
    Nanoseconds shown = 0;
    for (const Target& t : g.targets()) {
        const std::optional<Nanoseconds> at = t.shown_at();
        if (!at || t.is_bomb() || !t.alive_at(now)) continue;
        if (aim == nullptr || *at < shown) {
            aim = &t;
            shown = *at;
        }
    }
    if (aim == nullptr) return;
    const Vec2 c = aim->center();
    // Наведение — цепче: курсор держится на движущейся цели.
    const double k = g.options().action == Action::Hover ? std::min(1.0, 2.0 * pull) : pull;
    cursor_ = {cursor_.x + (c.x - cursor_.x) * k, cursor_.y + (c.y - cursor_.y) * k};
    if (g.options().action == Action::Hover) return;
    const double radius = aim->radius_at(now);
    if (radius < 6.0 || now - shown < kDemoReaction || now - last_click_ < kDemoClickGap) return;
    // Реакция прошла — последний сантиметр рывком, в стороне от центра:
    // точность у бота не идеальная.
    cursor_ = {c.x + radius * 0.3, c.y};
    click(button_of_color(aim->color()), now);
}

void Demo::play_peek(Nanoseconds now, double pull) {
    const Game& g = *game_;
    for (const Game::Enemy3D& e : g.enemies()) {
        if (!e.shown || !e.peek.present(now)) continue;
        // Взгляд — на голову противника из глаз игрока.
        const View want = view_at(head_center(e.peek.enemy_at(now)), g.spot());
        // Реакция прошла и голова не за укрытием — довести прицел и выстрелить.
        if (now - *e.shown >= kDemoReaction && now - last_click_ >= kDemoClickGap &&
            e.peek.shot(now, want, g.spot())) {
            cursor_ = {want.yaw, want.pitch};
            click(MouseButton::Left, now);
            return;
        }
        cursor_ = {cursor_.x + angle_delta(cursor_.x, want.yaw) * pull,
                   cursor_.y + (want.pitch - cursor_.y) * pull};
        return;
    }
}

}  // namespace aim::core
