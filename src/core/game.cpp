#include "core/game.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <utility>

#include "core/rounding.h"
#include "core/screen.h"

namespace aim::core {

namespace {

double combo_multiplier(int combo) {
    if (combo >= kComboTier2) return kComboMult2;
    if (combo >= kComboTier1) return kComboMult1;
    return 1.0;
}

int heatmap_cell(double coord, int cells, int size) {
    const auto cell = static_cast<int>(std::floor(coord * cells / size));
    return std::clamp(cell, 0, cells - 1);
}

// Кадров со стимулом, ждущих вывода, и выводов, которые помнит замер
// (D-75): вывод приходит через несколько кадров, а щелчок — позже.
constexpr std::size_t kKeptFrames = 64;

// Попыток найти честный выход противника, прежде чем он подождёт (Game).
constexpr int kPeekTries = 16;

double mean_ms(const std::vector<Nanoseconds>& values) {
    if (values.empty()) return 0.0;
    double sum = 0.0;
    for (const Nanoseconds v : values)
        sum += to_ms(v);
    return sum / static_cast<double>(values.size());
}

double median_ms(const std::vector<Nanoseconds>& values) {
    std::vector<double> out;
    out.reserve(values.size());
    for (const Nanoseconds v : values)
        out.push_back(to_ms(v));
    return median(std::move(out));
}

}  // namespace

double median(std::vector<double> values) {
    if (values.empty()) return 0.0;
    const std::size_t mid = values.size() / 2;
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid),
                     values.end());
    const double upper = values[mid];
    if (values.size() % 2 == 1) return upper;
    const double lower =
        *std::max_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid));
    return (lower + upper) / 2.0;
}

bool deducted(const GameSummary& summary) {
    return summary.display_hits > 0 || summary.input_ms > 0.0 || summary.correction_ms > 0.0;
}

Game::Game(const MeasureOptions& options, Random& rng, Nanoseconds start, Field field,
           std::optional<HealthProtocol> health)
    : options_(normalized(options)),
      health_(health),
      rules_(target_rules(options_)),
      max_lives_(options_.lives),
      rng_(rng),
      targets_(static_cast<std::size_t>(options_.targets)),
      start_(start),
      last_update_(start) {
    rules_.field = field;
    if (options_.ending == Ending::Time)
        ends_at_ = start + ms(static_cast<std::uint64_t>(options_.duration_s) * 1000);
    // Длительность замера здоровья — протокола, а не границ опций (10 мин).
    if (health_) ends_at_ = start + health_rules(*health_).duration;
    if (signal_stimulus()) {
        next_signal(start);
    } else if (peek_stimulus()) {
        enemies_.resize(static_cast<std::size_t>(options_.targets));
        if (options_.wave) {
            next_wave(start);
        } else {
            for (std::size_t i = 0; i < enemies_.size(); ++i)
                next_peek(i, start);
        }
    } else {
        // Цели — вразнобой: иначе все растут и истекают вместе (D-56).
        const std::size_t n = targets_.size();
        for (std::size_t i = 0; i < n; ++i)
            respawn(i, start + rules_.lifetime * i / n);
    }
}

void Game::respawn(std::size_t slot, Nanoseconds now) {
    // Новая — не рядом с прежней на этом месте и с остальными целями (D-56);
    // первые цели замера бомбами не бывают.
    std::vector<Vec2> avoid;
    avoid.reserve(targets_.size());
    avoid.push_back(targets_.at(slot).center());
    for (std::size_t i = 0; i < targets_.size(); ++i)
        if (i != slot) avoid.push_back(targets_[i].center());
    const bool allow_bomb = spawned_ >= static_cast<int>(targets_.size());
    targets_.at(slot) =
        Target::spawn_apart(rules_now(), options_.target_size, avoid, allow_bomb, now, rng_);
    ++spawned_;
}

int Game::speed_step() const {
    return options_.speedup ? (hits_ + tracked_) / kSpeedupHits : 0;
}

TargetRules Game::rules_now() const {
    TargetRules rules = rules_;
    const int step = speed_step();
    if (step == 0) return rules;
    const double life = static_cast<double>(rules_.lifetime) * std::pow(kSpeedupLifetime, step);
    rules.lifetime =
        std::min(rules_.lifetime, std::max(kSpeedupMinLifetime, static_cast<Nanoseconds>(life)));
    rules.speed = std::pow(kSpeedupSpeed, step);
    return rules;
}

Nanoseconds Game::after_pause(Nanoseconds from) {
    // Замер здоровья — пауза своего протокола (D-88): равномерно, как PVT.
    const Nanoseconds lo = health_ ? health_rules(*health_).pause_min : kScreenMinDelay;
    const Nanoseconds hi = health_ ? health_rules(*health_).pause_max : kScreenMaxDelay;
    const int delay_ms = rng_.between(static_cast<int>(lo / ms(1)), static_cast<int>(hi / ms(1)));
    return from + ms(static_cast<std::uint64_t>(delay_ms));
}

void Game::next_signal(Nanoseconds from) {
    signal_at_ = after_pause(from);
    signal_shown_.reset();
    // Пустая ли проба (D-83), когда подсказка и ложная ли она (D-86) —
    // шаги генератора только с опциями: без них прежние реплеи идут
    // прежними шагами. У пустой пробы подсказки нет.
    catch_ = options_.catch_trials && rng_.unit() < kCatchShare;
    cue_at_.reset();
    false_cue_ = false;
    if (options_.cue && !catch_) {
        const int lead = rng_.between(static_cast<int>(kCueMinLead / ms(1)),
                                      static_cast<int>(kCueMaxLead / ms(1)));
        cue_at_ = signal_at_ - ms(static_cast<std::uint64_t>(lead));
        false_cue_ = rng_.unit() < kCueFalseShare;
    }
    // Цвет сигнала — у выбора кнопки (D-84), тоже шагом только с опцией.
    signal_color_ = 0;
    if (rules_.colors > 1 && !no_signal()) signal_color_ = rng_.between(0, rules_.colors - 1);
    empty_counted_ = false;
}

void Game::advance_catch(Nanoseconds t) {
    while (no_signal()) {
        // Ложная подсказка — в счёте с её показа, пустая проба — с
        // несостоявшегося сигнала.
        const Nanoseconds counts_at = false_cue_ ? cue_at_.value_or(signal_at_) : signal_at_;
        if (t < counts_at) return;
        if (!empty_counted_) {
            ++(false_cue_ ? cue_false_ : catch_trials_);
            empty_counted_ = true;
        }
        const Nanoseconds closes = signal_at_ + kCatchWindow;
        if (t < closes) return;
        next_signal(closes);
    }
}

std::optional<double> Game::aim_angle() const {
    if (aim_shows_ == 0) return std::nullopt;
    return aim_angle_sum_ / aim_shows_;
}

bool Game::cue_lit(Nanoseconds t) const {
    if (!cue_at_ || t < *cue_at_ || signal_lit(t)) return false;
    return !no_signal() || t < signal_at_ + kCatchWindow;
}

void Game::next_peek(std::size_t slot, Nanoseconds from) {
    // Пауза до выхода — как у замера на цвет (D-58).
    const Nanoseconds start = after_pause(from);
    // Выход — честный с места игрока: в начале за укрытием, вышел — на
    // виду; несколько противников (D-61) не выходят в одно время в одно
    // место. Иначе — заново, до kPeekTries раз; не вышло (игрок зашёл за
    // укрытие) — противник ждёт до start и пробует снова после новой паузы:
    // на виду из ниоткуда он не появляется.
    const auto fits = [&](const Peek& p) {
        if (!p.fair_from(spot_)) return false;
        for (std::size_t i = 0; i < enemies_.size(); ++i)
            if (i != slot && p.overlaps(enemies_[i].peek)) return false;
        return true;
    };
    std::optional<Peek> found;
    for (int i = 0; i < kPeekTries && !found; ++i) {
        // Перебежка (D-66) — от ящика к ящику; иначе выход из-за укрытия.
        // Перебежка (D-66) — от ящика к ящику; стрейф (D-103) — бегает на
        // виду; иначе выход из-за укрытия.
        const Peek peek =
            options_.dash != Dash::None
                ? Peek::dash(options_.range, options_.dash, start, rng_, spot_)
            : options_.strafe != Strafe::None
                ? Peek::strafe(options_.range, options_.strafe, start, rules_now().lifetime, rng_,
                               spot_)
                : Peek::start(options_.arena, options_.range, start, rules_now().lifetime,
                              rules_.moves, rng_, spot_, view_.yaw);
        if (fits(peek)) found = peek;
    }
    Enemy3D& enemy = enemies_.at(slot);
    enemy = Enemy3D{};
    enemy.peek = found.value_or(Peek::idle(options_.arena, start));
    enemy.waiting = !found;
    // Признаки (D-86): шаги генератора — только с опцией и найденным
    // выходом, после него: без опции прежние реплеи идут прежними шагами. У
    // круга (D-103) шаги — всегда и без ложных.
    const bool ring = options_.arena == Arena::Ring;
    if ((options_.cue || ring) && found) {
        const int lead = rng_.between(static_cast<int>(kCueMinLead / ms(1)),
                                      static_cast<int>(kCueMaxLead / ms(1)));
        enemy.cue_at = start - ms(static_cast<std::uint64_t>(lead));
        enemy.cue_peek = found;
        enemy.false_cue = !ring && rng_.unit() < kCueFalseShare;
        // Ложный — никто не выходит: противник ждёт конца окна без штрафа.
        if (enemy.false_cue) {
            enemy.peek = Peek::idle(options_.arena, start + kCatchWindow);
            enemy.waiting = true;
        }
    }
}

void Game::next_wave(Nanoseconds from) {
    // Волна (D-103): одна пауза на всех, выходы — разом из-за разных ящиков
    // (overlaps: не у одного ящика), каждый честный с места игрока; кому
    // выхода не нашлось — ждёт до следующей волны.
    const Nanoseconds start = after_pause(from);
    wave_kill_.reset();
    for (std::size_t slot = 0; slot < enemies_.size(); ++slot) {
        std::optional<Peek> found;
        for (int i = 0; i < kPeekTries && !found; ++i) {
            const Peek peek =
                Peek::start(options_.arena, options_.range, start, rules_now().lifetime,
                            rules_.moves, rng_, spot_, view_.yaw);
            bool fits = peek.fair_from(spot_);
            for (std::size_t j = 0; j < slot && fits; ++j)
                if (!enemies_[j].waiting && peek.overlaps(enemies_[j].peek)) fits = false;
            if (fits) found = peek;
        }
        Enemy3D& enemy = enemies_[slot];
        enemy = Enemy3D{};
        enemy.peek = found.value_or(Peek::idle(options_.arena, start));
        enemy.waiting = !found;
    }
}

void Game::enemy_expired(Nanoseconds now) {
    combo_ = 0;
    ++expired_;
    events_.push_back({.kind = GameEventKind::Expired,
                       .position = {rules_.field.w / 2.0, rules_.field.h / 2.0},
                       .combo = combo_,
                       .score = score_});
    lose_life(now);
}

void Game::track_strafe(Enemy3D& e, Nanoseconds from, Nanoseconds to) {
    if (e.waiting || e.judged) return;
    const Peek& p = e.peek;
    const Nanoseconds lo = std::max(from, p.out_at());
    const Nanoseconds hi = std::min(to, p.back_at());
    if (hi > lo) {
        // Прицел кадра — на момент его конца; кадр за концом захода — на
        // последний миг захода.
        const Nanoseconds at = hi == to ? to : hi - 1;
        const bool on = p.hit(at, view_, spot_) != PeekHit::None;
        e.seen += hi - lo;
        if (on) e.held += hi - lo;
        // Разворот: прицел был на противнике — ждём срыва до kStrafeSlip;
        // сорвался — возврат, до следующего разворота.
        const std::vector<Nanoseconds> turns = p.turns();
        while (e.next_turn < turns.size() && turns[e.next_turn] <= at) {
            e.lost.reset();
            e.armed = e.on ? std::optional<Nanoseconds>(turns[e.next_turn]) : std::nullopt;
            ++e.next_turn;
        }
        if (e.armed && (!on || at - *e.armed > kStrafeSlip)) {
            if (!on && at - *e.armed <= kStrafeSlip) e.lost = e.armed;
            e.armed.reset();
        }
        if (e.lost && on) {
            returns_.push_back(at - *e.lost);
            e.lost.reset();
        }
        e.on = on;
    }
    if (to < p.back_at()) return;
    // Заход кончился: доля не ниже kStrafeHoldPass — засчитан (очки — до
    // двойных при полном удержании), ниже — как ушедший невзятый.
    e.judged = true;
    const double share =
        e.seen > 0 ? static_cast<double>(e.held) / static_cast<double>(e.seen) : 0.0;
    holds_.push_back(share);
    const Vec2 center{rules_.field.w / 2.0, rules_.field.h / 2.0};
    if (share < kStrafeHoldPass) {
        enemy_expired(to);
        return;
    }
    ++combo_;
    max_combo_ = std::max(max_combo_, combo_);
    ++tracked_;
    const int points = round_half_even(kBasePoints * 2.0 * share * combo_multiplier(combo_));
    score_ += points;
    events_.push_back({.kind = GameEventKind::Tracked,
                       .position = center,
                       .points = points,
                       .accuracy = share,
                       .combo = combo_,
                       .score = score_});
}

std::optional<double> Game::hold_now() const {
    if (!strafe() || enemies_.empty()) return std::nullopt;
    const Enemy3D& e = enemies_.front();
    if (e.seen > 0) return static_cast<double>(e.held) / static_cast<double>(e.seen);
    if (!holds_.empty()) return holds_.back();
    return std::nullopt;
}

std::optional<double> Game::hold_mean() const {
    if (holds_.empty()) return std::nullopt;
    return std::accumulate(holds_.begin(), holds_.end(), 0.0) / static_cast<double>(holds_.size());
}

std::optional<double> Game::return_median_ms() const {
    if (returns_.empty()) return std::nullopt;
    return median_ms(returns_);
}

bool Game::cue_shown(const Enemy3D& e, Nanoseconds t) const {
    if (!e.cue_at || t < *e.cue_at) return false;
    return e.false_cue ? !e.peek.gone(t) : !e.shown;
}

void Game::lose_life(Nanoseconds at) {
    if (options_.ending != Ending::Lives) return;
    ++lost_;
    if (lost_ >= max_lives_) end(EndReason::Lives, at);
}

void Game::end(EndReason why, Nanoseconds at) {
    if (over()) return;
    end_ = why;
    ended_at_ = std::max(at, start_);
}

void Game::record_miss(Vec2 point) {
    const int col = heatmap_cell(point.x, kHeatmapCols, rules_.field.w);
    const int row = heatmap_cell(point.y, kHeatmapRows, rules_.field.h);
    ++heatmap_[static_cast<std::size_t>(col)][static_cast<std::size_t>(row)];
}

void Game::hit(Nanoseconds shown, Rows rows, Nanoseconds t, bool chained) {
    const Nanoseconds reaction = t > shown ? t - shown : 0;
    ++combo_;
    max_combo_ = std::max(max_combo_, combo_);
    ++hits_;
    total_reaction_ += reaction;
    reactions_.push_back(reaction);
    HitTiming timing{
        .presented = shown, .rows = rows, .click = t, .display = std::nullopt, .chained = chained};
    for (const FrameDisplay& d : displays_)
        if (!chained && d.presented_at == shown) timing.display = display_delay(d, rows);
    hit_timing_.push_back(timing);
}

Nanoseconds Game::net_of(const HitTiming& hit) const {
    const Nanoseconds measured = hit.click > hit.presented ? hit.click - hit.presented : 0;
    // Щелчок к щелчку (волна, D-103): опрос мыши и поправка у обоих одни.
    if (hit.chained) return measured;
    const Nanoseconds cut = hit.display.value_or(0) + input_delay_ + correction_;
    return measured > cut ? measured - cut : 0;
}

void Game::note_shown(Nanoseconds presented_at) {
    if (std::find(shown_frames_.begin(), shown_frames_.end(), presented_at) != shown_frames_.end())
        return;
    if (shown_frames_.size() >= kKeptFrames) shown_frames_.erase(shown_frames_.begin());
    shown_frames_.push_back(presented_at);
}

bool Game::frame_displayed(const FrameDisplay& display) {
    const auto it = std::find(shown_frames_.begin(), shown_frames_.end(), display.presented_at);
    if (it == shown_frames_.end()) return false;
    shown_frames_.erase(it);
    if (displays_.size() >= kKeptFrames) displays_.erase(displays_.begin());
    displays_.push_back(display);
    // Щелчок раньше вывода (угадал момент) — вычет задним числом.
    for (HitTiming& h : hit_timing_)
        if (!h.display && !h.chained && h.presented == display.presented_at)
            h.display = display_delay(display, h.rows);
    return true;
}

void Game::set_correction(std::string hardware, Nanoseconds correction) {
    hardware_ = std::move(hardware);
    correction_ = correction;
}

bool Game::tone_due(Nanoseconds now) const {
    return sound_stimulus() && !over() && !signal_shown_ && !no_signal() && now >= signal_at_;
}

void Game::tone_played(Nanoseconds put_at) {
    if (!sound_stimulus() || over() || signal_shown_) return;
    signal_shown_ = put_at;
    tone_out_.reset();
    events_.push_back(
        {.kind = GameEventKind::Tone, .position = {}, .combo = combo_, .score = score_});
}

bool Game::tone_output(Nanoseconds put_at, Nanoseconds out_at) {
    if (!sound_stimulus()) return false;
    const Nanoseconds out = std::max(out_at, put_at);
    bool known = false;
    if (signal_shown_ == put_at && !tone_out_) {
        tone_out_ = out;
        known = true;
    }
    // Щелчок раньше, чем узнали вывод, — вычет задним числом.
    for (HitTiming& h : hit_timing_)
        if (!h.display && h.presented == put_at) {
            h.display = out - put_at;
            known = true;
        }
    return known;
}

void Game::click(MouseButton button, Vec2 point, Nanoseconds t, bool raw) {
    if (over()) return;
    if (health_) {
        // Время вышло в паузе — конца ждёт update; начатая проба — щелчок в
        // неё (D-88).
        if (t >= ends_at_ && !(signal_at_ < ends_at_)) {
            end(EndReason::Time, std::max(ends_at_, probe_done_));
            return;
        }
        raw_click_ = raw;
        click_screen(button, point, t);
        if (t >= ends_at_) end(EndReason::Time, t);
        return;
    }
    if (options_.ending == Ending::Time && t >= ends_at_) {
        // Щелчок после конца времени в замер не идёт.
        end(EndReason::Time, ends_at_);
        return;
    }
    if (signal_stimulus()) {
        click_screen(button, point, t);
    } else if (peek_stimulus()) {
        click_peek(button, {.yaw = point.x, .pitch = point.y}, t);
    } else {
        click_target(button, point, t);
    }
}

void Game::click_peek(MouseButton button, View view, Nanoseconds t) {
    // Выстрел — ЛКМ (D-58); прицел — в центре поля. У стрейфа (D-103)
    // стрелять не нужно: щелчки не в счёт.
    if (button != MouseButton::Left || strafe()) return;
    ++shots_;
    const Vec2 crosshair{rules_.field.w / 2.0, rules_.field.h / 2.0};
    const auto shown = [&](const Enemy3D& e) { return e.shown && *e.shown <= t; };
    if (std::none_of(enemies_.begin(), enemies_.end(), shown)) {
        // Выстрел, когда никого не видно, — фальстарт и новый выход
        // каждого, после новой паузы (D-58, D-61): как у замера на цвет,
        // стрельба наугад выход не приближает. С одним противником — те же
        // шаги генератора, что до D-61: прежние реплеи повторяются.
        combo_ = 0;
        ++misses_;
        // Выстрел после ложного признака (D-86) — и в его счёт; щелчки кадра
        // разбираются раньше update — сам признак в счёт и здесь.
        bool after_false = false;
        for (Enemy3D& e : enemies_) {
            if (!e.false_cue || !e.cue_at || t < *e.cue_at) continue;
            after_false = true;
            if (!e.cue_sounded) {
                e.cue_sounded = true;
                ++cue_false_;
            }
        }
        if (after_false) ++cue_false_clicks_;
        events_.push_back({.kind = GameEventKind::FalseStart,
                           .position = crosshair,
                           .combo = combo_,
                           .score = score_});
        lose_life(t);
        if (options_.wave && !over()) {
            next_wave(t);
            return;
        }
        for (std::size_t i = 0; i < enemies_.size() && !over(); ++i)
            next_peek(i, t);
        return;
    }
    // Попадание — в ближнего на луче из тех, кого видно.
    std::optional<std::size_t> slot;
    PeekShot best;
    for (std::size_t i = 0; i < enemies_.size(); ++i) {
        if (!shown(enemies_[i])) continue;
        const std::optional<PeekShot> s = enemies_[i].peek.shot(t, view, spot_);
        if (s && (!slot || s->distance < best.distance)) {
            slot = i;
            best = *s;
        }
    }
    if (!slot) {
        combo_ = 0;
        ++misses_;
        events_.push_back(
            {.kind = GameEventKind::Miss, .position = crosshair, .combo = combo_, .score = score_});
        lose_life(t);
        return;
    }
    // В голову — точность 100 % и вдвое больше очков, в тело — 50 %.
    const bool head = best.where == PeekHit::Head;
    const std::size_t taken = slot.value_or(0);
    // Строки противника на экране не считаются: всё поле — самый ранний
    // свет (D-75). Волна (D-103): время на противника — у первого от показа
    // волны, у следующих — от предыдущего попадания.
    const Rows field_rows{.top = 0, .bottom = static_cast<double>(rules_.field.h)};
    if (options_.wave && wave_kill_) {
        hit(*wave_kill_, field_rows, t, true);
    } else if (options_.wave) {
        Nanoseconds first = t;
        for (const Enemy3D& e : enemies_)
            if (e.shown && *e.shown <= t) first = std::min(first, *e.shown);
        hit(first, field_rows, t);
    } else {
        hit(enemies_.at(taken).shown.value_or(t), field_rows, t);
    }
    const int points = round_half_even(kBasePoints * (head ? 2.0 : 1.0) * combo_multiplier(combo_));
    const double accuracy = head ? 1.0 : 0.5;
    score_ += points;
    precision_sum_ += accuracy;
    events_.push_back({.kind = GameEventKind::Hit,
                       .position = crosshair,
                       .points = points,
                       .accuracy = accuracy,
                       .reaction = reactions_.back(),
                       .net = net_of(hit_timing_.back()),
                       .combo = combo_,
                       .score = score_});
    if (!options_.wave) {
        next_peek(taken, t);
        return;
    }
    // Снятый — прочь со сцены до новой волны; сняты или ушли все — новая.
    Enemy3D& enemy = enemies_.at(taken);
    enemy.peek = Peek::idle(options_.arena, t);
    enemy.done = true;
    wave_kill_ = t;
    if (std::ranges::all_of(enemies_, &Enemy3D::done)) next_wave(t);
}

void Game::click_screen(MouseButton button, Vec2 point, Nanoseconds t) {
    // Любой кнопкой — ЛКМ, ПКМ и средней; у выбора по цвету (D-84) — как у
    // целей: ЛКМ и ПКМ, кнопки 4 и 5 — у четырёх цветов.
    const bool side = button == MouseButton::X1 || button == MouseButton::X2;
    if (rules_.colors > 1 ? (side ? rules_.colors < 4 : button == MouseButton::Middle) : side)
        return;
    ++shots_;
    advance_catch(t);
    if (!signal_shown_ || t < *signal_shown_) {
        // Фальстарт: щелчок раньше, чем смена цвета показана (D-12); в окне
        // пустой пробы — ещё и щелчок в ней (D-83), после ложной подсказки —
        // щелчок по ложной (D-86).
        if (catch_ && t >= signal_at_) ++catch_clicks_;
        if (false_cue_ && cue_at_ && t >= *cue_at_) ++cue_false_clicks_;
        combo_ = 0;
        ++misses_;
        events_.push_back({.kind = GameEventKind::FalseStart,
                           .position = point,
                           .combo = combo_,
                           .score = score_});
        if (health_)
            health_marks_.push_back(
                {.kind = ProbeKind::FalseStart, .click = t, .button = button, .raw = raw_click_});
        lose_life(t);
        next_signal(t);
        return;
    }
    if (rules_.colors > 1 && button != button_of_color(signal_color_)) {
        // Не та кнопка — ошибка выбора (D-84): промах, жизнь, новая пауза.
        combo_ = 0;
        ++misses_;
        ++choice_errors_;
        events_.push_back({.kind = GameEventKind::Miss,
                           .position = point,
                           .color = signal_color_,
                           .combo = combo_,
                           .score = score_});
        lose_life(t);
        next_signal(t);
        return;
    }
    // Окно сменило цвет целиком: строки — всё поле. У звука вычет — вывод
    // тона (D-85).
    hit(*signal_shown_, {.top = 0, .bottom = static_cast<double>(rules_.field.h)}, t);
    if (sound_stimulus() && tone_out_) hit_timing_.back().display = *tone_out_ - *signal_shown_;
    if (health_) {
        health_marks_.push_back({.kind = ProbeKind::Response,
                                 .signal = *signal_shown_,
                                 .click = t,
                                 .button = button,
                                 .raw = raw_click_,
                                 .hit = hit_timing_.size() - 1});
        probe_done_ = t;
    }
    events_.push_back({.kind = GameEventKind::Hit,
                       .position = point,
                       .reaction = reactions_.back(),
                       .net = net_of(hit_timing_.back()),
                       .combo = combo_,
                       .score = score_});
    next_signal(t);
}

void Game::click_target(MouseButton button, Vec2 point, Nanoseconds t) {
    if (rules_.hover) return;
    // Кнопки 4 и 5 — только у целей четырёх цветов (D-55); иначе не выстрел.
    const bool side = button == MouseButton::X1 || button == MouseButton::X2;
    if (side ? rules_.colors < 4 : button != MouseButton::Left && button != MouseButton::Right)
        return;
    ++shots_;
    // Цель под щелчком — верхняя из показанных, то есть нарисованная
    // последней (D-56); судит она одна: не той кнопкой по ней — промах, а не
    // попадание по цели или бомбе под ней.
    std::size_t slot = targets_.size();
    HitInfo info;
    for (std::size_t i = targets_.size(); i-- > 0;) {
        info = targets_[i].hit(point, button, t);
        if (info.under) {
            slot = i;
            break;
        }
    }
    if (slot == targets_.size() || !info.hit) {
        // Мимо всех целей или не той кнопкой — промах.
        combo_ = 0;
        ++misses_;
        record_miss(point);
        events_.push_back({.kind = GameEventKind::Miss,
                           .position = point,
                           .color = targets_.front().color(),
                           .combo = combo_,
                           .score = score_});
        lose_life(t);
        return;
    }
    const Target& target = targets_[slot];
    if (info.bomb) {
        events_.push_back({.kind = GameEventKind::Bomb,
                           .position = point,
                           .color = target.color(),
                           .combo = combo_,
                           .score = score_});
        end(EndReason::Bomb, t);
        return;
    }

    // Попадание возможно только по показанной цели (Target::hit), так что
    // shown_at есть и не позже t.
    hit(target.shown_at().value_or(t), target.shown_rows(), t);
    const int points = target.points(combo_multiplier(combo_));
    score_ += points;
    precision_sum_ += info.accuracy;
    events_.push_back({.kind = GameEventKind::Hit,
                       .position = point,
                       .color = target.color(),
                       .points = points,
                       .accuracy = info.accuracy,
                       .reaction = reactions_.back(),
                       .net = net_of(hit_timing_.back()),
                       .combo = combo_,
                       .score = score_});
    respawn(slot, t);
}

void Game::update_health(Nanoseconds now) {
    // 30 с без ответа — провал и новая пауза (М0): от показа сигнала, а
    // кадра с ним не было (окно свёрнуто) — от смены в логике. Кадры
    // стояли дольше — провалы досчитываются все, но не после конца.
    for (;;) {
        std::optional<Nanoseconds> lit = signal_shown_;
        if (!lit && signal_lit(now) && signal_at_ < ends_at_) lit = signal_at_;
        if (!lit || now < *lit + kHealthTimeout) break;
        const Nanoseconds at = *lit + kHealthTimeout;
        health_marks_.push_back({.kind = ProbeKind::Timeout, .signal = *lit, .click = at});
        ++expired_;
        combo_ = 0;
        events_.push_back({.kind = GameEventKind::Expired,
                           .position = {rules_.field.w / 2.0, rules_.field.h / 2.0},
                           .combo = combo_,
                           .score = score_});
        probe_done_ = at;
        next_signal(at);
    }
    // Время вышло: в паузе — конец; сигнал уже начался — проба
    // доигрывается (М1).
    if (now >= ends_at_ && !(signal_at_ < ends_at_))
        end(EndReason::Time, std::max(ends_at_, probe_done_));
}

void Game::update(Nanoseconds now, Vec2 cursor, std::uint8_t walk) {
    if (over()) return;
    if (health_) {
        last_update_ = std::max(last_update_, now);
        update_health(now);
        return;
    }
    if (options_.ending == Ending::Time && now >= ends_at_) {
        end(EndReason::Time, ends_at_);
        return;
    }
    const Nanoseconds dt = now > last_update_ ? now - last_update_ : 0;
    last_update_ = std::max(last_update_, now);
    if (signal_stimulus()) {
        advance_catch(now);
        return;
    }
    if (peek_stimulus()) {
        view_ = {.yaw = cursor.x, .pitch = cursor.y};
        // Ходьба, присед и прыжок — за время кадра с клавишами кадра (D-60,
        // D-68); глаза — по телу: показ, честный выход и выстрел — из них.
        if (options_.walking) {
            stance_ = stepped(stance_, walk, dt);
            spot_ =
                walked(spot_, walk, view_.yaw, dt, scene_of(options_.arena), walk_speed(stance_));
            spot_.eye = eye_height(stance_);
        }
        for (std::size_t i = 0; i < enemies_.size() && !over(); ++i) {
            // Признак (D-86): шаги — со стороны выхода от взгляда игрока;
            // ложный — в счёт с его показа.
            Enemy3D& e = enemies_[i];
            if (e.cue_at && e.cue_peek && now >= *e.cue_at && !e.cue_sounded) {
                e.cue_sounded = true;
                if (e.false_cue) ++cue_false_;
                const Vec3 c = to_view(e.cue_peek->exit_corner(), view_, spot_);
                const double across = std::hypot(c.x, c.z);
                events_.push_back({.kind = GameEventKind::Cue,
                                   .position = {rules_.field.w / 2.0, rules_.field.h / 2.0},
                                   .combo = combo_,
                                   .score = score_,
                                   .pan = across > 0.0 ? c.x / across : 0.0});
            }
            // Стрейф (D-103): удержание за кадр; заход кончился — оценён.
            if (strafe()) track_strafe(e, now - dt, now);
            if (over()) break;
            if (!enemies_[i].peek.gone(now)) continue;
            // Волна (D-103): ушедший или ждавший — в счёт волны, новая —
            // когда кончатся все.
            if (options_.wave) {
                if (e.done) continue;
                e.done = true;
                if (!e.waiting) enemy_expired(now);
                continue;
            }
            // Ждал честного выхода — пробует снова, без штрафа; стрейф
            // оценён в конце захода.
            if (enemies_[i].waiting || strafe()) {
                next_peek(i, now);
                continue;
            }
            enemy_expired(now);
            if (!over()) next_peek(i, now);
        }
        if (options_.wave && !over() && std::ranges::all_of(enemies_, &Enemy3D::done))
            next_wave(now);
        return;
    }

    for (std::size_t i = 0; i < targets_.size() && !over(); ++i) {
        Target& target = targets_[i];
        // Цель, которая ещё не появилась (D-56), не движется и не копит
        // наводку.
        if (now < target.spawned_at()) continue;
        if (!target.alive_at(now)) {
            // Истёкшая бомба исчезает без штрафа; обычная цель — обрыв серии
            // и, по жизням, минус жизнь (D-14).
            if (!target.is_bomb()) {
                combo_ = 0;
                ++expired_;
                events_.push_back({.kind = GameEventKind::Expired,
                                   .position = target.center(),
                                   .color = target.color(),
                                   .combo = combo_,
                                   .score = score_});
                lose_life(now);
            }
            if (!over()) respawn(i, now);
            continue;
        }

        if (rules_.moves) target.move(dt);
        if (rules_.hover && target.hover(cursor, dt, now)) {
            // Наведение — без множителя серии; попадания и выстрелы не
            // считаются: точность и реакция — меры щелчков.
            const int points = target.points(1.0);
            score_ += points;
            ++tracked_;
            events_.push_back({.kind = GameEventKind::Tracked,
                               .position = target.center(),
                               .color = target.color(),
                               .points = points,
                               .combo = combo_,
                               .score = score_});
            respawn(i, now);
        }
    }
}

void Game::frame_presented(Nanoseconds frame_time, Nanoseconds presented_at) {
    if (over()) return;
    if (signal_stimulus()) {
        // У звука кадр сигнала не несёт: сигнал — подача тона (tone_played).
        if (screen_stimulus() && !signal_shown_ && signal_lit(frame_time)) {
            signal_shown_ = presented_at;
            note_shown(presented_at);
        }
        return;
    }
    if (peek_stimulus()) {
        // Реакция — от первого кадра, где противник виден (D-12, D-58); у
        // круга (D-103) — где его не закрывает сцена, куда бы игрок ни
        // смотрел: в реакцию входит разворот.
        const bool ring = options_.arena == Arena::Ring;
        for (Enemy3D& e : enemies_)
            if (!e.shown && (ring ? e.peek.in_sight(frame_time, spot_)
                                  : e.peek.visible(frame_time, view_, rules_.field, spot_))) {
                e.shown = presented_at;
                note_shown(presented_at);
                // Префайр (D-67) и признаки (D-86): насколько прицел был на
                // голове в кадре показа.
                if (options_.prefire || options_.cue) {
                    aim_angle_sum_ +=
                        angle_to(view_, head_center(e.peek.enemy_at(frame_time)), spot_);
                    ++aim_shows_;
                }
            }
        return;
    }
    for (Target& target : targets_) {
        const bool was = target.shown_at().has_value();
        target.mark_shown(frame_time, presented_at);
        if (!was && target.shown_at()) note_shown(presented_at);
    }
}

void Game::finish(EndReason why, Nanoseconds now) {
    end(why, now);
}

std::vector<HealthProbe> Game::health_probes() const {
    std::vector<HealthProbe> out;
    out.reserve(health_marks_.size());
    for (const HealthMark& m : health_marks_) {
        HealthProbe p{.kind = m.kind,
                      .signal = m.signal > start_ ? m.signal - start_ : 0,
                      .click = m.click > start_ ? m.click - start_ : 0,
                      .button = m.button,
                      .raw = m.raw};
        if (m.kind == ProbeKind::Response) {
            const HitTiming& h = hit_timing_.at(m.hit);
            p.reaction_ms = to_ms(h.click > h.presented ? h.click - h.presented : 0);
            p.net_ms = to_ms(net_of(h));
            p.display_ms = to_ms(h.display.value_or(0));
            p.input_ms = to_ms(input_delay_);
            p.correction_ms = to_ms(correction_);
        } else if (m.kind == ProbeKind::Timeout) {
            p.reaction_ms = to_ms(kHealthTimeout);
            p.net_ms = p.reaction_ms;
        }
        out.push_back(p);
    }
    return out;
}

std::optional<Game::Feedback> Game::health_feedback(Nanoseconds now) const {
    if (!health_ || health_marks_.empty()) return std::nullopt;
    const HealthMark& m = health_marks_.back();
    if (now < m.click || now >= m.click + kHealthFeedback) return std::nullopt;
    Feedback f{.kind = m.kind};
    if (m.kind == ProbeKind::Response) f.net_ms = to_ms(net_of(hit_timing_.at(m.hit)));
    return f;
}

MeasureOptions health_options(HealthProtocol protocol) {
    MeasureOptions o;
    o.stimulus = Stimulus::Screen;
    o.ending = Ending::Time;
    o.duration_s = static_cast<int>(health_rules(protocol).duration / ms(1000));
    return o;
}

Nanoseconds Game::time_left(Nanoseconds now) const {
    if (options_.ending != Ending::Time) return 0;
    const Nanoseconds at = over() ? ended_at_ : now;
    return at < ends_at_ ? ends_at_ - at : 0;
}

double Game::accuracy() const {
    return shots_ > 0 ? 100.0 * hits_ / shots_ : 0.0;
}

double Game::avg_reaction_ms() const {
    return hits_ > 0 ? to_ms(total_reaction_) / hits_ : 0.0;
}

double Game::median_reaction_ms() const {
    std::vector<double> values;
    values.reserve(reactions_.size());
    for (const Nanoseconds r : reactions_)
        values.push_back(to_ms(r));
    return median(std::move(values));
}

std::vector<Nanoseconds> Game::net_reactions() const {
    std::vector<Nanoseconds> out;
    out.reserve(hit_timing_.size());
    for (const HitTiming& h : hit_timing_)
        out.push_back(net_of(h));
    return out;
}

double Game::avg_net_ms() const {
    return mean_ms(net_reactions());
}

double Game::median_net_ms() const {
    return median_ms(net_reactions());
}

double Game::precision() const {
    return hits_ > 0 && !signal_stimulus() ? 100.0 * precision_sum_ / hits_ : 0.0;
}

std::vector<GameEvent> Game::take_events() {
    return std::exchange(events_, {});
}

GameSummary Game::summary() const {
    GameSummary s;
    s.options = options_;
    s.field = rules_.field;
    s.score = score_;
    s.hits = hits_;
    s.shots = shots_;
    s.misses = misses_;
    s.expired = expired_;
    s.tracked = tracked_;
    s.max_combo = max_combo_;
    s.accuracy = accuracy();
    s.avg_reaction_ms = avg_reaction_ms();
    s.median_reaction_ms = median_reaction_ms();
    const std::vector<Nanoseconds> net = net_reactions();
    s.avg_net_ms = mean_ms(net);
    s.median_net_ms = median_ms(net);
    s.net_ms.reserve(net.size());
    for (const Nanoseconds r : net)
        s.net_ms.push_back(to_ms(r));
    std::vector<Nanoseconds> display;
    for (const HitTiming& h : hit_timing_)
        if (h.display) display.push_back(*h.display);
    s.display_hits = static_cast<int>(display.size());
    s.display_ms = mean_ms(display);
    s.input_ms = to_ms(input_delay_);
    s.hardware = hardware_;
    s.correction_ms = to_ms(correction_);
    s.precision = precision();
    s.catch_trials = catch_trials_;
    s.catch_clicks = catch_clicks_;
    s.cue_false = cue_false_;
    s.cue_false_clicks = cue_false_clicks_;
    s.choice_errors = choice_errors_;
    s.aim_angle_deg = aim_angle().value_or(0.0);
    s.hold_pct = hold_mean().value_or(0.0) * 100.0;
    s.return_ms = return_median_ms().value_or(0.0);
    s.end = end_;
    const Nanoseconds until = over() ? ended_at_ : last_update_;
    s.duration_ms = static_cast<int>((until > start_ ? until - start_ : 0) / ms(1));
    s.reactions_ms.reserve(reactions_.size());
    for (const Nanoseconds r : reactions_)
        s.reactions_ms.push_back(to_ms(r));
    return s;
}

}  // namespace aim::core
