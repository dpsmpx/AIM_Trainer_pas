#include "core/flow.h"

#include <algorithm>
#include <climits>
#include <utility>

#include "core/overload.h"

namespace aim::core {

Flow::Flow(Profile& profile, Random& seeds, MenuInput& menu, RandomFactory make_random,
           std::function<LocalTime()> clock)
    : profile_(profile),
      seeds_(seeds),
      menu_(menu),
      make_random_(std::move(make_random)),
      clock_(std::move(clock)) {}

void Flow::go(Screen to) {
    if (to == screen_) return;
    events_.emplace_back(ScreenChanged{.from = screen_, .to = to});
    screen_ = to;
}

void Flow::start_countdown(Nanoseconds now) {
    // Без устройства вывода замер на звук не начинается (D-85).
    if (options_.stimulus == Stimulus::Sound && !sound_ready_) {
        events_.emplace_back(SoundMissing{});
        return;
    }
    game_.reset();
    recorder_.reset();
    countdown_started_ = now;
    // Поле — на весь замер: окно сменит размер — поле прежнее (D-52).
    run_field_ = field_;
    go(Screen::Countdown);
}

void Flow::start_plan(RunPlan plan) {
    const auto sounds = [](const Stage& st) {
        return std::ranges::any_of(
            st.variants, [](const MeasureOptions& o) { return o.stimulus == Stimulus::Sound; });
    };
    // Без устройства вывода сценарий со звуком не начинается вовсе (D-85):
    // не на середине.
    if (!sound_ready_ && std::ranges::any_of(plan, sounds)) {
        events_.emplace_back(SoundMissing{});
        return;
    }
    health_.reset();
    // Ступени «Усложнять» (D-100) — игрока: из профиля по номеру сценария.
    plan_scenario_ = menu_.run_scenario();
    std::vector<AdaptState> adapt;
    if (const Scenario* s = plan_owner()) adapt = s->adapt;
    plan_.emplace(std::move(plan), std::move(adapt));
    restart_plan();
}

Scenario* Flow::plan_owner() {
    // Свой или предустановленный (D-109): ступени — у профиля.
    return plan_scenario_ ? find_scenario(profile_, *plan_scenario_) : nullptr;
}

void Flow::start_stage() {
    if (!plan_) return;
    options_ = plan_->options();
    start_countdown(now_);
}

void Flow::restart_plan() {
    if (!plan_) return;
    plan_->restart(seeds_);
    start_stage();
}

void Flow::next_stage() {
    if (!plan_) return;
    if (plan_->next() == ScenarioRun::Next::Done) {
        events_.emplace_back(ScenarioFinished{.plan = plan_->plan(),
                                              .runs = plan_->runs(),
                                              .stages_passed = plan_->stages_passed(),
                                              .passed = plan_->passed()});
        // Итог сценария: кнопки — тоже через kResultButtonsDelay.
        result_shown_ = now_;
        go(Screen::ScenarioOver);
        return;
    }
    plan_->advance(seeds_);
    start_stage();
}

const ScenarioRun* Flow::scenario() const {
    const bool shown = screen_ == Screen::Countdown || screen_ == Screen::Game ||
                       screen_ == Screen::GameOver || screen_ == Screen::ScenarioOver;
    return shown && plan_ && plan_->composite() && !health_ ? &*plan_ : nullptr;
}

void Flow::pass_game_events() {
    if (!game_) return;
    for (const GameEvent& e : game_->take_events()) {
        // Замер здоровья — не игра (D-96): ни звука, ни эффектов, ни
        // достижений — на поле только сигнал и реакция числом.
        if (health_) continue;
        events_.emplace_back(e);
        for (const int id : achievements_on_event(profile_, e, game_->options().stimulus))
            events_.emplace_back(AchievementUnlocked{.id = id});
    }
}

void Flow::finish_health() {
    if (!game_ || !health_) return;
    pass_game_events();
    HealthSession s;
    s.when = health_when_;
    s.protocol = *health_;
    s.series = profile_.settings.health_series;
    s.hardware = health_key_;
    s.complete = game_->end_reason() == EndReason::Time;
    s.raw_input = health_raw_;
    s.focus_lost = health_focus_lost_;
    s.resized = health_resized_;
    s.survey = health_survey_;
    s.probes = game_->health_probes();
    health_done_ = std::move(s);
    health_.reset();
    go(Screen::Menu);
}

void Flow::start_health(HealthProtocol protocol, std::optional<HealthSurvey> survey,
                        Nanoseconds now) {
    if (screen_ != Screen::Menu) return;
    health_ = protocol;
    plan_.reset();
    health_survey_ = survey;
    options_ = health_options(protocol);
    start_countdown(now);
}

void Flow::set_health_hardware(std::string key, bool raw_input) {
    health_key_ = std::move(key);
    health_raw_ = raw_input;
}

void Flow::health_disturbed(bool focus_lost, bool resized) {
    if (!health_ || screen_ != Screen::Game) return;
    health_focus_lost_ = health_focus_lost_ || focus_lost;
    health_resized_ = health_resized_ || resized;
}

std::optional<HealthSession> Flow::take_health() {
    std::optional<HealthSession> out = std::move(health_done_);
    health_done_.reset();
    return out;
}

void Flow::finish_run() {
    if (!game_ || finished_) return;
    finished_ = true;
    pass_game_events();
    RunRecord run{.when = clock_ ? clock_() : LocalTime{}, .summary = game_->summary()};
    run.summary.seed = seed_;
    const FinishResult result = finish_game(profile_, run);
    for (const int id : result.unlocked)
        events_.emplace_back(AchievementUnlocked{.id = id});
    std::shared_ptr<const Replay> replay = recorder_ ? recorder_->take(run) : nullptr;
    recorder_.reset();
    // Замер этапа — в ход сценария: условие и что дальше (D-97); ступени —
    // в профиль сценария (D-100), его запишет итог замера.
    if (plan_ && plan_->composite()) {
        plan_->finish(run);
        if (Scenario* s = plan_owner())
            for (std::size_t i = 0; i < plan_->adapt().size(); ++i)
                if (!plan_->adapt()[i].rule.empty())
                    set_adapt_state(*s, static_cast<int>(i), plan_->adapt()[i]);
    }
    last_run_ = RunFinished{
        .record = std::move(run), .new_best = result.new_best, .replay = std::move(replay)};
    events_.emplace_back(*last_run_);
}

void Flow::show_result() {
    finish_run();
    result_shown_ = now_;
    go(Screen::GameOver);
}

void Flow::play(std::shared_ptr<const Replay> replay, Nanoseconds now, Screen back) {
    options_ = replay->run.summary.options;
    player_.emplace(std::move(replay), make_random_, now);
    replay_back_ = back;
    go(Screen::Replay);
}

bool Flow::replay_offered() const {
    return last_run_ && last_run_->new_best && last_run_->replay != nullptr;
}

bool Flow::click_result(const ClickInput& click) {
    // Как меню, итог читает только ЛКМ; щелчок из замера — мимо (AUD-02).
    if (click.button != MouseButton::Left || click.time < result_shown_ + kResultButtonsDelay)
        return true;
    // Реплей нового рекорда с записанным входом — третья кнопка (D-46).
    std::shared_ptr<const Replay> offered;
    if (last_run_ && last_run_->new_best) offered = last_run_->replay;
    const bool with_replay = offered != nullptr;
    // Итог этапа составного сценария (D-97): «Дальше» первой; «Ещё раз» —
    // сценарий с первого этапа.
    const bool staged = scenario() != nullptr;
    if (staged && result_button(ResultButton::Next, with_replay, true).contains(click.position)) {
        next_stage();
        return false;
    }
    if (result_button(ResultButton::Again, with_replay, staged).contains(click.position)) {
        if (staged) {
            restart_plan();
        } else {
            start_countdown(now_);
        }
        return false;
    }
    if (result_button(ResultButton::Menu, with_replay, staged).contains(click.position)) {
        go(Screen::Menu);
        return false;
    }
    if (offered && result_button(ResultButton::Replay, true, staged).contains(click.position)) {
        play(std::move(offered), now_, Screen::GameOver);
        return false;
    }
    return true;
}

bool Flow::handle_menu(const Input& event) {
    return std::visit(Overload{[&](const ClickInput& c) {
                                   std::optional<RunPlan> plan = menu_.click(c);
                                   if (!plan) return true;
                                   start_plan(std::move(*plan));
                                   return false;
                               },
                               [&](const KeyInput& k) {
                                   menu_.key(k);
                                   return true;
                               },
                               [&](const WheelInput& w) {
                                   menu_.wheel(w);
                                   return true;
                               },
                               [&](const TextInput& t) {
                                   menu_.text(t);
                                   return true;
                               }},
                      event);
}

bool Flow::handle_game(const Input& event) {
    if (!game_) return true;
    // Ссылка — до смены экрана: start_countdown сбрасывает замер.
    Game& game = *game_;
    if (const auto* c = std::get_if<ClickInput>(&event)) {
        if (recorder_) recorder_->click(c->button, c->position, c->time, now_);
        game.click(c->button, c->position, c->time, c->raw);
        pass_game_events();
        if (!game.over()) return true;
        if (health_)
            finish_health();
        else
            show_result();
        return false;
    }
    const auto* key = std::get_if<KeyInput>(&event);
    if (key == nullptr) return true;  // колёсико и текст замер не читает
    switch (key->key) {
        case Key::R:  // заново, замер не записывается
            start_countdown(now_);
            return false;
        case Key::M:  // в меню, замер записывается
            if (recorder_) recorder_->finish(EndReason::ToMenu, key->time, now_);
            game.finish(EndReason::ToMenu, key->time);
            if (health_) {
                finish_health();
                return false;
            }
            finish_run();
            go(Screen::Menu);
            return false;
        case Key::Escape:  // конец попытки (D-40)
            if (recorder_) recorder_->finish(EndReason::GaveUp, key->time, now_);
            game.finish(EndReason::GaveUp, key->time);
            if (health_)
                finish_health();
            else
                show_result();
            return false;
        case Key::Space:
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
        case Key::Tab:
        case Key::Shortcut: return true;
    }
    return true;
}

bool Flow::handle_result(const Input& event) {
    if (const auto* c = std::get_if<ClickInput>(&event)) return click_result(*c);
    const auto* k = std::get_if<KeyInput>(&event);
    if (k == nullptr) return true;
    // В 3D с ходьбой Space — ещё и прыжок (D-68): нажатый в самом конце
    // замера, он итог не пропускает — до kResultButtonsDelay мимо, как щелчок.
    const bool jumps = game_ && game_->peek_stimulus() && game_->options().walking;
    if (k->key == Key::Space && jumps && k->time < result_shown_ + kResultButtonsDelay) return true;
    // Итог этапа (D-97): Space и Enter — «Дальше», R — сценарий заново.
    if (scenario() != nullptr) {
        if (k->key == Key::Space || k->key == Key::Enter) {
            next_stage();
            return false;
        }
        if (k->key == Key::R) {
            restart_plan();
            return false;
        }
    }
    if (k->key == Key::Space || k->key == Key::M) {
        go(Screen::Menu);
        return false;
    }
    if (k->key == Key::R) {
        start_countdown(now_);
        return false;
    }
    return true;
}

bool Flow::handle_scenario_over(const Input& event) {
    if (const auto* c = std::get_if<ClickInput>(&event)) {
        if (c->button != MouseButton::Left || c->time < result_shown_ + kResultButtonsDelay)
            return true;
        if (result_button(ResultButton::Again, false).contains(c->position)) {
            restart_plan();
            return false;
        }
        if (result_button(ResultButton::Menu, false).contains(c->position)) {
            go(Screen::Menu);
            return false;
        }
        return true;
    }
    const auto* k = std::get_if<KeyInput>(&event);
    if (k == nullptr) return true;
    if (k->key == Key::Space || k->key == Key::M) {
        go(Screen::Menu);
        return false;
    }
    if (k->key == Key::R) {
        restart_plan();
        return false;
    }
    return true;
}

bool Flow::handle(const Input& event) {
    switch (screen_) {
        case Screen::Menu: return handle_menu(event);
        case Screen::Countdown:
            // Щелчки отсчёт не читает и гасит: в замер они не попадут (AUD-02).
            // M — в меню; у замера здоровья и Esc, как обещает его отсчёт.
            if (const auto* k = std::get_if<KeyInput>(&event);
                k && (k->key == Key::M || (health_ && k->key == Key::Escape))) {
                health_.reset();
                go(Screen::Menu);
                return false;
            }
            return true;
        case Screen::Game: return handle_game(event);
        case Screen::GameOver: return handle_result(event);
        case Screen::ScenarioOver: return plan_ ? handle_scenario_over(event) : true;
        case Screen::Shoot: {
            // Съёмка (D-89): щелчок любой кнопкой — вспышка; Esc или M — назад.
            if (const auto* c = std::get_if<ClickInput>(&event)) {
                if (shoot_) shoot_->click(c->time);
                return true;
            }
            const auto* k = std::get_if<KeyInput>(&event);
            if (k == nullptr || (k->key != Key::Escape && k->key != Key::M)) return true;
            if (shoot_)
                events_.emplace_back(ShootFinished{.visible = shoot_->visible_ms(input_delay_)});
            shoot_.reset();
            go(Screen::Menu);
            return false;
        }
        case Screen::Sensor: {
            // Вторая мышь (D-89): мышь-датчик и её движение — из сырого
            // ввода (sensor_reports); Пробел — смены, Esc или M — назад.
            const auto* k = std::get_if<KeyInput>(&event);
            if (k == nullptr) return true;
            if (k->key == Key::Space && sensor_) sensor_->begin(k->time);
            if (k->key != Key::Escape && k->key != Key::M) return true;
            if (sensor_)
                events_.emplace_back(
                    SensorFinished{.correction = sensor_->correction_ms(),
                                   .seen = sensor_->seen(),
                                   .flips = static_cast<int>(sensor_->flips().size())});
            sensor_.reset();
            go(Screen::Menu);
            return false;
        }
        case Screen::Replay: {
            // Реплей только смотрят: щелчки и колёсико — мимо.
            const auto* k = std::get_if<KeyInput>(&event);
            if (k == nullptr) return true;
            if (k->key == Key::Escape || k->key == Key::Space || k->key == Key::M) {
                player_.reset();
                go(replay_back_);
                return false;
            }
            return true;
        }
    }
    return true;
}

void Flow::input(std::span<const Input> events, Nanoseconds now) {
    now_ = now;
    for (const Input& event : events) {
        if (!handle(event)) break;  // экран сменился: остальное — не ему
    }
}

void Flow::update(Nanoseconds now, Vec2 cursor, std::uint8_t walk) {
    now_ = now;
    switch (screen_) {
        case Screen::Countdown:
            if (now >= countdown_started_ + kCountdown) {
                // Замер — с конца отсчёта, а не с кадра, который его заметил;
                // у замера свой генератор с записанным началом (D-39).
                game_.reset();
                seed_ = (static_cast<std::uint64_t>(seeds_.between(0, INT_MAX)) << 31U) ^
                        static_cast<std::uint64_t>(seeds_.between(0, INT_MAX));
                run_random_ = make_random_(seed_);
                // Замер здоровья: окно ушло во весь экран на отсчёте (D-96) —
                // поле — уже его.
                if (health_) run_field_ = field_;
                game_.emplace(options_, *run_random_, countdown_started_ + kCountdown, run_field_,
                              health_);
                game_->set_input_delay(input_delay_);
                if (hardware_)
                    game_->set_correction(hardware_->name,
                                          correction(*hardware_, options_.stimulus));
                // Запись реплеев выключена — вход не пишется (D-45); у замера
                // здоровья реплея нет — его пробы в файле здоровья.
                if (profile_.settings.replays && !health_)
                    recorder_.emplace(options_, seed_, countdown_started_ + kCountdown);
                if (health_) {
                    health_when_ = clock_ ? clock_() : LocalTime{};
                    health_focus_lost_ = false;
                    health_resized_ = false;
                }
                finished_ = false;
                go(Screen::Game);
            }
            break;
        case Screen::Game: {
            if (!game_) break;
            Game& game = *game_;
            if (recorder_) recorder_->update(now, cursor, walk);
            game.update(now, cursor, walk);
            pass_game_events();
            if (game.over()) {
                if (health_)
                    finish_health();
                else
                    show_result();
            }
            break;
        }
        case Screen::Replay:
            if (player_) {
                player_->advance(now);
                // События — эффектам и звуку; достижений и записи нет.
                for (const GameEvent& e : player_->game().take_events())
                    events_.emplace_back(e);
            }
            break;
        case Screen::Sensor:
            if (sensor_) sensor_->update(now);
            break;
        case Screen::Menu:
        case Screen::GameOver:
        case Screen::ScenarioOver:
        case Screen::Shoot: break;
    }
}

void Flow::frame_presented(Nanoseconds frame_time, Nanoseconds presented_at) {
    if (screen_ == Screen::Shoot && shoot_) shoot_->frame_presented(frame_time, presented_at);
    if (screen_ == Screen::Sensor && sensor_) sensor_->frame_presented(frame_time, presented_at);
    if (screen_ != Screen::Game || !game_) return;
    if (recorder_) recorder_->shown(frame_time, presented_at);
    game_->frame_presented(frame_time, presented_at);
}

void Flow::frame_displayed(Nanoseconds frame_time, const FrameDisplay& display) {
    if (screen_ == Screen::Shoot && shoot_) (void)shoot_->frame_displayed(display);
    if (screen_ == Screen::Sensor && sensor_) (void)sensor_->frame_displayed(display);
    if (screen_ != Screen::Game || !game_) return;
    if (game_->frame_displayed(display) && recorder_) recorder_->displayed(frame_time, display);
}

bool Flow::tone_due() const {
    return screen_ == Screen::Game && game_ && game_->tone_due(now_);
}

void Flow::tone_played(Nanoseconds put_at) {
    if (screen_ != Screen::Game || !game_) return;
    if (recorder_) recorder_->tone(now_, put_at);
    game_->tone_played(put_at);
    pass_game_events();
}

void Flow::tone_output(Nanoseconds put_at, Nanoseconds out_at) {
    if (screen_ != Screen::Game || !game_) return;
    if (game_->tone_output(put_at, out_at) && recorder_)
        recorder_->tone_output(now_, put_at, out_at);
}

void Flow::start_shoot() {
    if (screen_ != Screen::Menu) return;
    shoot_.emplace(field_);
    go(Screen::Shoot);
}

void Flow::start_sensor() {
    if (screen_ != Screen::Menu) return;
    sensor_.emplace(field_, seeds_);
    go(Screen::Sensor);
}

void Flow::sensor_reports(std::span<const RawReport> reports) {
    if (screen_ != Screen::Sensor || !sensor_) return;
    for (const RawReport& r : reports)
        sensor_->report(r);
}

void Flow::start_replay(std::shared_ptr<const Replay> replay, Nanoseconds now) {
    if (screen_ != Screen::Menu || !replay) return;
    play(std::move(replay), now, Screen::Menu);
}

const Game* Flow::game() const {
    if (screen_ == Screen::Replay) return player_ ? &player_->game() : nullptr;
    if ((screen_ == Screen::Game || screen_ == Screen::GameOver) && game_) return &*game_;
    return nullptr;
}

std::optional<Field> Flow::field() const {
    switch (screen_) {
        case Screen::Countdown: return run_field_;
        case Screen::Game: return game_ ? game_->field() : run_field_;
        case Screen::Replay:
            if (player_) return player_->game().field();
            return std::nullopt;
        case Screen::Shoot:
        case Screen::Sensor: return field_;
        case Screen::Menu:
            if (menu_.full_window()) return field_;
            return std::nullopt;
        case Screen::GameOver:
        case Screen::ScenarioOver: return std::nullopt;
    }
    return std::nullopt;
}

const ReplayPlayer* Flow::replay() const {
    return screen_ == Screen::Replay && player_ ? &*player_ : nullptr;
}

int Flow::countdown_value(Nanoseconds now) const {
    if (screen_ != Screen::Countdown) return 0;
    const Nanoseconds elapsed = now > countdown_started_ ? now - countdown_started_ : 0;
    const auto passed = static_cast<int>(elapsed / ms(1000));
    return passed >= 3 ? 1 : 3 - passed;
}

std::vector<FlowEvent> Flow::take_events() {
    return std::exchange(events_, {});
}

}  // namespace aim::core
