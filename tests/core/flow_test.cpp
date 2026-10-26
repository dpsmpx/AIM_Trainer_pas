// Экраны и переходы (docs/ARCHITECTURE.md, §5): нажатия не переходят между
// экранами (AUD-02, сценарии 5–7), клавиши не теряются (AUD-16).

#include "core/flow.h"

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <variant>
#include <vector>

#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

constexpr Nanoseconds kT0 = ms(1'000);

// Меню для тестов: щелчок правее x = 400 запускает «Классику» с общими
// настройками settings.
class FakeMenu final : public MenuInput {
public:
    std::optional<RunPlan> click(const ClickInput& c) override {
        clicks.push_back(c);
        if (c.position.x > 400 && c.button == MouseButton::Left) {
            if (plan) return plan;
            return RunPlan{stage_of(preset_options(preset, settings))};
        }
        return std::nullopt;
    }
    void key(const KeyInput& k) override { keys.push_back(k); }
    void wheel(const WheelInput& w) override { wheels.push_back(w); }
    void text(const TextInput& t) override { texts.push_back(t); }
    [[nodiscard]] std::optional<int> run_scenario() const override { return scenario; }

    PresetSettings settings;
    std::optional<int> scenario;  ///< номер сценария профиля (D-100)
    int preset = 1;
    std::optional<RunPlan> plan;  ///< составной сценарий вместо «Классики» (D-97)
    std::vector<ClickInput> clicks;
    std::vector<KeyInput> keys;
    std::vector<WheelInput> wheels;
    std::vector<TextInput> texts;
};

ClickInput click_at(double x, double y, Nanoseconds t, MouseButton b = MouseButton::Left) {
    return {.button = b, .position = {x, y}, .time = t};
}

KeyInput key(Key k, Nanoseconds t) {
    return {.key = k, .time = t};
}

// Генератор замера: места целей по очереди (200, 200) и (600, 400).
std::unique_ptr<Random> scripted_spots(std::uint64_t /*seed*/) {
    auto rng = std::make_unique<ScriptedRandom>();
    for (int i = 0; i < 40; ++i)
        rng->ints(i % 2 == 0 ? std::initializer_list<int>{200, 200}
                             : std::initializer_list<int>{600, 400});
    return rng;
}

struct Fixture {
    // Меню → отсчёт щелчком в t, отсчёт до конца; возвращает начало забега.
    Nanoseconds start_game(Nanoseconds t) {
        const std::vector<Input> in{click_at(500, 50, t)};
        flow.input(in, t);
        flow.update(t + kCountdown, {});
        return t + kCountdown;
    }

    void send(std::vector<Input> in, Nanoseconds now) { flow.input(in, now); }

    Profile profile;
    ScriptedRandom seeds;
    FakeMenu menu;
    Flow flow{profile, seeds, menu, scripted_spots, [] { return LocalTime{.year = 2026}; }};
};

template <class T>
int count_of(const std::vector<FlowEvent>& events) {
    int n = 0;
    for (const FlowEvent& e : events)
        n += std::holds_alternative<T>(e) ? 1 : 0;
    return n;
}

TEST(Flow, ClickStartingModeDoesNotReachGame) {
    Fixture f;
    // Щелчок запуска и ещё два в том же кадре: второй, третий — уже не меню.
    f.send({click_at(500, 50, kT0), click_at(500, 50, kT0 + ms(5)), key(Key::Escape, kT0 + ms(6))},
           kT0 + ms(10));
    EXPECT_EQ(f.flow.screen(), Screen::Countdown);
    EXPECT_EQ(f.menu.clicks.size(), 1U);
    EXPECT_EQ(f.flow.countdown_value(kT0 + ms(10)), 3);
    EXPECT_EQ(f.flow.countdown_value(kT0 + ms(1010)), 2);
    EXPECT_EQ(f.flow.countdown_value(kT0 + ms(2999)), 1);
    f.flow.update(kT0 + ms(10) + kCountdown - 1, {});
    EXPECT_EQ(f.flow.screen(), Screen::Countdown);
    f.flow.update(kT0 + ms(10) + kCountdown, {});
    ASSERT_EQ(f.flow.screen(), Screen::Game);
    const Game* g = f.flow.game();
    ASSERT_NE(g, nullptr);
    EXPECT_EQ(g->shots(), 0) << "сценарий 5: до первого щелчка выстрелов нет";
    EXPECT_EQ(g->lives_left(), 15);
    EXPECT_EQ(g->target().spawned_at(), kT0 + ms(10) + kCountdown) << "замер — с конца отсчёта";
}

TEST(Flow, RightClickInMenuAndClicksInCountdownDoNotReachGame) {
    Fixture f;
    f.send({click_at(100, 100, kT0, MouseButton::Right)}, kT0);
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    f.send({click_at(500, 50, kT0 + ms(100))}, kT0 + ms(100));
    f.send({click_at(300, 300, kT0 + ms(500)), click_at(300, 300, kT0 + ms(501))}, kT0 + ms(510));
    f.flow.update(kT0 + ms(100) + kCountdown, {});
    ASSERT_EQ(f.flow.screen(), Screen::Game);
    EXPECT_EQ(f.flow.game()->shots(), 0) << "сценарий 6";
}

TEST(Flow, FieldIsTakenAtCountdownAndKeptForTheRun) {
    // Поле замера — окна при начале отсчёта (D-52): окно сменило размер в
    // отсчёте и в замере — поле прежнее; меню и итог — 800×600 (пусто).
    Fixture f;
    EXPECT_EQ(f.flow.field(), std::nullopt) << "меню";
    f.flow.set_field({.w = 1600, .h = 900});
    f.send({click_at(500, 50, kT0)}, kT0);
    EXPECT_EQ(f.flow.field(), (Field{1600, 900}));
    f.flow.set_field({.w = 1000, .h = 700});
    f.flow.update(kT0 + kCountdown, {});
    ASSERT_EQ(f.flow.screen(), Screen::Game);
    EXPECT_EQ(f.flow.game()->field(), (Field{1600, 900}));
    EXPECT_EQ(f.flow.field(), (Field{1600, 900}));
    f.send({key(Key::Escape, kT0 + kCountdown + ms(100))}, kT0 + kCountdown + ms(100));
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    EXPECT_EQ(f.flow.field(), std::nullopt) << "итог";
    ASSERT_TRUE(f.flow.last_run());
    EXPECT_EQ(f.flow.last_run().value_or(RunFinished{}).record.summary.field, (Field{1600, 900}));
    // R — новый отсчёт с полем окна сейчас.
    f.send({key(Key::R, kT0 + kCountdown + ms(200))}, kT0 + kCountdown + ms(200));
    EXPECT_EQ(f.flow.field(), (Field{1000, 700}));
}

TEST(Flow, CountdownMGoesToMenu) {
    Fixture f;
    f.send({click_at(500, 50, kT0)}, kT0);
    f.send({key(Key::M, kT0 + ms(500))}, kT0 + ms(500));
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    f.flow.update(kT0 + kCountdown, {});
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(f.flow.game(), nullptr);
}

TEST(Flow, GameOverClickDoesNotReachMenu) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    f.send({key(Key::Escape, start + ms(100))}, start + ms(100));
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    ASSERT_NE(f.flow.game(), nullptr) << "итоги и тепловая карта — на Game Over";
    const std::size_t menu_clicks = f.menu.clicks.size();
    f.send({click_at(500, 50, start + ms(200)), key(Key::Space, start + ms(300))}, start + ms(300));
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(f.menu.clicks.size(), menu_clicks) << "сценарий 7: щелчок Game Over гаснет там же";
}

TEST(Flow, SpaceRightAfterWalking3DIsAJumpNotMenu) {
    // В 3D с ходьбой Space — прыжок (D-68): в первые kResultButtonsDelay
    // итога он мимо, потом — в меню, как прежде.
    Profile profile;
    ScriptedRandom seeds;
    FakeMenu menu;
    menu.preset = 5;
    Flow flow{
        profile, seeds, menu,
        [](std::uint64_t) -> std::unique_ptr<Random> { return std::make_unique<ScriptedRandom>(); },
        [] { return LocalTime{.year = 2026}; }};
    const std::vector<Input> start{click_at(500, 50, kT0)};
    flow.input(start, kT0);
    flow.update(kT0 + kCountdown, {});
    ASSERT_EQ(flow.screen(), Screen::Game);
    ASSERT_TRUE(flow.game()->peek_stimulus());
    const Nanoseconds shown = kT0 + kCountdown + ms(100);
    const std::vector<Input> esc{key(Key::Escape, shown)};
    flow.input(esc, shown);
    ASSERT_EQ(flow.screen(), Screen::GameOver);
    const std::vector<Input> jump{key(Key::Space, shown + ms(300))};
    flow.input(jump, shown + ms(300));
    EXPECT_EQ(flow.screen(), Screen::GameOver) << "прыжок в конце замера итог не пропускает";
    const std::vector<Input> later{key(Key::Space, shown + kResultButtonsDelay)};
    flow.input(later, shown + kResultButtonsDelay);
    EXPECT_EQ(flow.screen(), Screen::Menu);
}

TEST(Flow, RunTakesHardwareCorrectionAtStart) {
    // Набор оборудования (D-89): замер берёт поправку при начале; у звука
    // — только мыши.
    for (const int preset : {1, 7}) {
        Profile profile;
        ScriptedRandom seeds;
        FakeMenu menu;
        menu.preset = preset;
        Flow flow{profile, seeds, menu,
                  [](std::uint64_t) -> std::unique_ptr<Random> {
                      return std::make_unique<ScriptedRandom>();
                  },
                  [] { return LocalTime{.year = 2026}; }};
        flow.set_hardware(
            HardwareSet{.name = "Набор", .monitor_ms = 5.0, .mouse_ms = 1.5, .date = {}});
        const std::vector<Input> start{click_at(500, 50, kT0)};
        flow.input(start, kT0);
        flow.update(kT0 + kCountdown, {});
        ASSERT_NE(flow.game(), nullptr);
        const GameSummary s = flow.game()->summary();
        EXPECT_EQ(s.hardware, "Набор");
        EXPECT_DOUBLE_EQ(s.correction_ms, preset == 7 ? 1.5 : 6.5) << preset;
    }
}

TEST(Flow, ShootScreenFlashesAndReturnsShotsToMenu) {
    // Экран съёмки калибровки (D-89): из меню; щелчок — вспышка, Esc —
    // в меню с тем, что видела программа у вспышек.
    Fixture f;
    f.flow.set_field({.w = 800, .h = 600});
    f.flow.set_input_delay(ms(1) / 2);
    f.flow.start_shoot();
    ASSERT_EQ(f.flow.screen(), Screen::Shoot);
    ASSERT_NE(f.flow.shoot(), nullptr);
    EXPECT_EQ(f.flow.field(), (Field{.w = 800, .h = 600}));
    f.send({click_at(10, 10, kT0, MouseButton::Right)}, kT0);
    f.flow.update(kT0 + ms(5), {});
    f.flow.frame_presented(kT0 + ms(5), kT0 + ms(7));
    EXPECT_TRUE(f.flow.shoot()->flash_lit(kT0 + ms(5)));
    EXPECT_TRUE(f.menu.clicks.empty()) << "щелчки съёмки — не меню";
    (void)f.flow.take_events();
    f.send({key(Key::Escape, kT0 + ms(500))}, kT0 + ms(500));
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(f.flow.shoot(), nullptr);
    std::vector<std::optional<double>> visible;
    for (const FlowEvent& e : f.flow.take_events())
        if (const auto* s = std::get_if<ShootFinished>(&e)) visible = s->visible;
    ASSERT_EQ(visible.size(), 1U);
    EXPECT_DOUBLE_EQ(visible[0].value_or(0), 7.5) << "7 мс до показа и опрос";
    // Не из меню — ничего.
    const Nanoseconds start = f.start_game(kT0 + ms(600));
    f.flow.start_shoot();
    EXPECT_EQ(f.flow.screen(), Screen::Game);
    (void)start;
}

TEST(Flow, SensorScreenMeasuresAndReturnsCorrectionToMenu) {
    // Экран замера второй мышью (D-89, способ 3): из меню; датчик — по
    // нажатию, опрос — по его отчётам, Пробел — смены; щелчки — не меню;
    // Esc — в меню с поправкой.
    Fixture f;
    f.flow.set_field({.w = 800, .h = 600});
    f.flow.start_sensor();
    ASSERT_EQ(f.flow.screen(), Screen::Sensor);
    ASSERT_NE(f.flow.sensor(), nullptr);
    EXPECT_EQ(f.flow.field(), (Field{.w = 800, .h = 600}));
    f.send({click_at(10, 10, kT0)}, kT0);
    EXPECT_TRUE(f.menu.clicks.empty()) << "щелчки экрана замера — не меню";
    std::vector<RawReport> reports{{.time = kT0, .device = 5, .dx = 0, .dy = 0, .pressed = true}};
    for (int i = 1; i <= 250; ++i)
        reports.push_back({.time = kT0 + ms(static_cast<std::uint64_t>(i)),
                           .device = 5,
                           .dx = 1,
                           .dy = 0,
                           .pressed = false});
    f.flow.sensor_reports(reports);
    ASSERT_EQ(f.flow.sensor()->step(), SensorStep::Place);
    f.send({key(Key::Space, kT0 + ms(300))}, kT0 + ms(300));
    ASSERT_EQ(f.flow.sensor()->step(), SensorStep::Flips);
    // Кадр каждые 10 мс; датчик замечает смену через 15 мс после показа.
    Nanoseconds t = kT0 + ms(300);
    std::size_t reported = 0;
    while (f.flow.sensor()->step() != SensorStep::Done) {
        t += ms(10);
        f.flow.update(t, {});
        f.flow.frame_presented(t, t + ms(2));
        const Sensor& s = *f.flow.sensor();
        std::vector<RawReport> seen;
        for (; reported < s.flips().size() && s.flips()[reported].presented; ++reported)
            seen.push_back({.time = s.flips()[reported].presented.value_or(0) + ms(15),
                            .device = 5,
                            .dx = 1,
                            .dy = 0,
                            .pressed = false});
        f.flow.sensor_reports(seen);
    }
    (void)f.flow.take_events();
    f.send({key(Key::Escape, t)}, t);
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(f.flow.sensor(), nullptr);
    std::optional<SensorFinished> done;
    for (const FlowEvent& e : f.flow.take_events())
        if (const auto* s = std::get_if<SensorFinished>(&e)) done = *s;
    ASSERT_TRUE(done.has_value());
    EXPECT_EQ(done.value_or(SensorFinished{}).seen, kSensorFlips);
    EXPECT_DOUBLE_EQ(done.value_or(SensorFinished{}).correction.value_or(-1), 15.0 - 0.5)
        << "отчёт через 15 мс, вывода нет, полпериода опроса 1000 Гц";
}

TEST(Flow, SoundRunNeedsOutputDevice) {
    // Без устройства вывода замер на звук не начинается (D-85).
    Fixture f;
    f.menu.preset = 7;
    f.flow.set_sound_ready(false);
    f.send({click_at(500, 50, kT0)}, kT0);
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(count_of<SoundMissing>(f.flow.take_events()), 1);
    f.flow.set_sound_ready(true);
    f.send({click_at(500, 50, kT0 + ms(10))}, kT0 + ms(10));
    EXPECT_EQ(f.flow.screen(), Screen::Countdown);
}

Vec2 center_of(ResultButton b, bool with_replay) {
    const Rect r = result_button(b, with_replay);
    return {(r.x1 + r.x2) / 2.0, (r.y1 + r.y2) / 2.0};
}

TEST(Flow, ResultButtonsWorkAfterDelay) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    const Nanoseconds shown = start + ms(100);
    f.send({key(Key::Escape, shown)}, shown);
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    EXPECT_EQ(f.flow.result_shown_at(), shown);
    const bool replay = f.flow.replay_offered();
    const Vec2 again = center_of(ResultButton::Again, replay);
    // Щелчок, начатый в замере, кнопку не нажимает (AUD-02, D-46).
    const Nanoseconds early = shown + kResultButtonsDelay - 1;
    f.send({click_at(again.x, again.y, early)}, early);
    EXPECT_EQ(f.flow.screen(), Screen::GameOver);
    // ПКМ и щелчок мимо кнопок — ничего.
    const Nanoseconds later = shown + kResultButtonsDelay;
    f.send({click_at(again.x, again.y, later, MouseButton::Right), click_at(5, 5, later)}, later);
    EXPECT_EQ(f.flow.screen(), Screen::GameOver);
    f.send({click_at(again.x, again.y, later), key(Key::M, later)}, later);
    EXPECT_EQ(f.flow.screen(), Screen::Countdown) << "«Ещё раз» — тот же набор";
    EXPECT_EQ(f.flow.options(), preset_options(1, f.menu.settings));
    EXPECT_EQ(f.profile.runs.size(), 1U);
}

// Составной сценарий (D-97): «Классика» без условия, затем этап с
// точностью от 80 % и двумя попытками.
RunPlan two_stages() {
    Stage aim = stage_of(preset_options(1, {}));
    aim.variants.push_back(preset_options(4, {}));
    aim.pass_accuracy = 80;
    aim.attempts = 2;
    return {stage_of(preset_options(1, {})), aim};
}

// Замер этапа с момента t: отсчёт, Esc — итог; возвращает время итога.
Nanoseconds play_stage(Fixture& f, Nanoseconds t) {
    f.flow.update(t + kCountdown, {});
    const Nanoseconds end = t + kCountdown + ms(100);
    f.send({key(Key::Escape, end)}, end);
    return end;
}

TEST(Flow, StagesGoOnRepeatAndFinish) {
    Fixture f;
    f.menu.plan = two_stages();
    f.send({click_at(500, 50, kT0)}, kT0);
    ASSERT_EQ(f.flow.screen(), Screen::Countdown);
    ASSERT_NE(f.flow.scenario(), nullptr);
    EXPECT_EQ(f.flow.scenario()->stage(), 0);
    Nanoseconds t = play_stage(f, kT0);
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    EXPECT_TRUE(f.flow.scenario()->last().value_or(StageResult{}).passed()) << "без условия";
    // «Дальше» — кнопкой после задержки итога.
    const Vec2 next = [&] {
        const Rect r = result_button(ResultButton::Next, f.flow.replay_offered(), true);
        return Vec2{(r.x1 + r.x2) / 2.0, (r.y1 + r.y2) / 2.0};
    }();
    t += kResultButtonsDelay;
    f.send({click_at(next.x, next.y, t)}, t);
    ASSERT_EQ(f.flow.screen(), Screen::Countdown);
    EXPECT_EQ(f.flow.scenario()->stage(), 1);
    EXPECT_EQ(f.flow.options(), normalized(preset_options(1, {}))) << "вариант 0 по генератору";
    t = play_stage(f, t);
    EXPECT_FALSE(f.flow.scenario()->last().value_or(StageResult{}).passed()) << "точность 0";
    EXPECT_EQ(f.flow.scenario()->next(), ScenarioRun::Next::Repeat);
    f.flow.take_events();
    f.send({key(Key::Enter, t)}, t);
    ASSERT_EQ(f.flow.screen(), Screen::Countdown);
    EXPECT_EQ(f.flow.scenario()->attempt(), 2);
    t = play_stage(f, t);
    EXPECT_EQ(f.flow.scenario()->next(), ScenarioRun::Next::Done);
    f.flow.take_events();
    f.send({key(Key::Space, t)}, t);
    EXPECT_EQ(f.flow.screen(), Screen::ScenarioOver) << "итог сценария";
    ASSERT_NE(f.flow.scenario(), nullptr);
    const std::vector<FlowEvent> events = f.flow.take_events();
    ASSERT_EQ(count_of<ScenarioFinished>(events), 1);
    for (const FlowEvent& e : events)
        if (const auto* done = std::get_if<ScenarioFinished>(&e)) {
            EXPECT_FALSE(done->passed);
            EXPECT_EQ(done->stages_passed, 1);
            ASSERT_EQ(done->runs.size(), 3U);
            EXPECT_EQ(done->runs[2].stage, 1);
            EXPECT_EQ(done->runs[2].attempt, 2);
            EXPECT_EQ(done->plan, two_stages());
        }
    EXPECT_EQ(f.profile.runs.size(), 3U) << "этапы — обычные замеры";
    // Итог сценария: кнопки — через задержку; «Ещё раз» — с первого этапа,
    // Space — в меню.
    const Rect again = result_button(ResultButton::Again, false);
    const Vec2 at{(again.x1 + again.x2) / 2.0, (again.y1 + again.y2) / 2.0};
    f.send({click_at(at.x, at.y, t + kResultButtonsDelay - 1)}, t + kResultButtonsDelay - 1);
    EXPECT_EQ(f.flow.screen(), Screen::ScenarioOver);
    f.send({click_at(at.x, at.y, t + kResultButtonsDelay)}, t + kResultButtonsDelay);
    ASSERT_EQ(f.flow.screen(), Screen::Countdown);
    EXPECT_EQ(f.flow.scenario()->stage(), 0);
    t = play_stage(f, t + kResultButtonsDelay);
    f.send({key(Key::Space, t)}, t);
    t = play_stage(f, t);
    f.send({key(Key::Space, t)}, t);
    t = play_stage(f, t);
    f.send({key(Key::Space, t)}, t);
    ASSERT_EQ(f.flow.screen(), Screen::ScenarioOver);
    f.send({key(Key::Space, t)}, t);
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(f.flow.scenario(), nullptr);
}

TEST(Flow, StageResultRestartsOrLeavesScenario) {
    Fixture f;
    f.menu.plan = two_stages();
    f.send({click_at(500, 50, kT0)}, kT0);
    Nanoseconds t = play_stage(f, kT0);
    // R на итоге этапа — сценарий с первого этапа.
    f.send({key(Key::Space, t)}, t);
    t = play_stage(f, t);
    ASSERT_EQ(f.flow.scenario()->stage(), 1);
    f.send({key(Key::R, t)}, t);
    ASSERT_EQ(f.flow.screen(), Screen::Countdown);
    EXPECT_EQ(f.flow.scenario()->stage(), 0);
    EXPECT_TRUE(f.flow.scenario()->runs().empty());
    // R в замере — этап заново, без записи.
    f.flow.update(t + kCountdown, {});
    f.send({key(Key::R, t + kCountdown + ms(10))}, t + kCountdown + ms(10));
    EXPECT_EQ(f.flow.screen(), Screen::Countdown);
    EXPECT_EQ(f.flow.scenario()->stage(), 0);
    // M на итоге — сценарий брошен: без ScenarioFinished.
    t = play_stage(f, t + kCountdown + ms(10));
    f.flow.take_events();
    f.send({key(Key::M, t)}, t);
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(count_of<ScenarioFinished>(f.flow.take_events()), 0);
}

TEST(Flow, AdaptiveStepsComeFromProfileAndGoBack) {
    // «Усложнять» (D-100): ступень — из профиля сценария, после замера —
    // обратно туда.
    Fixture f;
    Stage stage = stage_of(preset_options(1, {}));
    stage.pass_accuracy = 80;
    stage.adapt = {.option = AdaptOption::Lifetime, .easy = 1000, .hard = 400, .steps = 4};
    f.profile.scenarios.emplace_back();
    Scenario& sc = f.profile.scenarios.front();
    sc.id = 7;
    sc.stages = {stage};
    set_adapt_state(sc, 0,
                    {.step = 2, .streak = 0, .best = 2, .rule = adapt_rule_key(stage.adapt)});
    f.menu.plan = RunPlan{stage};
    f.menu.scenario = 7;
    f.send({click_at(500, 50, kT0)}, kT0);
    ASSERT_NE(f.flow.scenario(), nullptr);
    EXPECT_EQ(f.flow.scenario()->step(), 2);
    EXPECT_EQ(f.flow.options().lifetime_ms, 800);
    // Esc сразу — точности нет: неудача, ступень легче.
    play_stage(f, kT0);
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    EXPECT_EQ(adapt_state(f.profile.scenarios.front(), 0).step, 1);
    EXPECT_EQ(adapt_state(f.profile.scenarios.front(), 0).best, 2);
    // Не сценарий профиля — ступени не пишутся.
    Fixture other;
    other.profile.scenarios.emplace_back();
    other.menu.plan = RunPlan{stage};
    other.send({click_at(500, 50, kT0)}, kT0);
    play_stage(other, kT0);
    EXPECT_TRUE(other.profile.scenarios.front().adapt.empty());
    // Предустановленный — ступени в профиле, по его номеру (D-109).
    Fixture preset;
    preset.menu.plan = RunPlan{stage};
    preset.menu.scenario = preset_id(1);
    preset.send({click_at(500, 50, kT0)}, kT0);
    play_stage(preset, kT0);
    EXPECT_EQ(find_scenario(preset.profile, preset_id(1))->adapt.size(), 1U);
}

TEST(Flow, ScenarioWithSoundStageNeedsOutputDevice) {
    Fixture f;
    RunPlan plan = two_stages();
    plan.back().variants.push_back(preset_options(7, {}));
    f.menu.plan = plan;
    f.flow.set_sound_ready(false);
    f.send({click_at(500, 50, kT0)}, kT0);
    EXPECT_EQ(f.flow.screen(), Screen::Menu) << "звук — хоть в одном варианте";
    EXPECT_EQ(count_of<SoundMissing>(f.flow.take_events()), 1);
}

TEST(Flow, SimpleRunHasNoStages) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    EXPECT_EQ(f.flow.scenario(), nullptr);
    f.send({key(Key::Escape, start + ms(100))}, start + ms(100));
    EXPECT_EQ(f.flow.scenario(), nullptr);
    const Rect none = result_button(ResultButton::Next, false);
    EXPECT_EQ(none.x2 - none.x1, 0) << "«Дальше» нет";
    f.send({key(Key::Space, start + ms(200))}, start + ms(200));
    EXPECT_EQ(f.flow.screen(), Screen::Menu) << "Space — в меню, как прежде";
    EXPECT_EQ(count_of<ScenarioFinished>(f.flow.take_events()), 0);
}

TEST(Flow, ResultMenuButtonGoesToMenu) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    f.send({key(Key::Escape, start)}, start);
    const Vec2 menu = center_of(ResultButton::Menu, f.flow.replay_offered());
    const Nanoseconds t = start + kResultButtonsDelay + ms(1);
    f.send({click_at(menu.x, menu.y, t)}, t);
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(f.menu.clicks.size(), 1U) << "щелчок итога в меню не уходит";
}

TEST(Flow, ReplayFromResultReturnsToResult) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    f.flow.update(start + ms(15), {});
    f.flow.frame_presented(start + ms(15), start + ms(16));
    const Vec2 c = f.flow.game()->target().center();
    f.send({click_at(c.x, c.y, start + ms(100))}, start + ms(105));
    f.send({key(Key::Escape, start + ms(200))}, start + ms(200));
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    ASSERT_TRUE(f.flow.replay_offered()) << "первый замер набора — рекорд, вход записан";
    const GameSummary result = f.flow.game()->summary();
    f.flow.take_events();

    const Vec2 replay = center_of(ResultButton::Replay, true);
    const Nanoseconds t = start + ms(200) + kResultButtonsDelay;
    f.send({click_at(replay.x, replay.y, t)}, t);
    ASSERT_EQ(f.flow.screen(), Screen::Replay);
    ASSERT_NE(f.flow.replay(), nullptr);
    f.flow.update(t + ms(500), {});
    EXPECT_EQ(f.flow.game()->summary().hits, result.hits) << "реплей — этот же замер";
    f.send({key(Key::Escape, t + ms(600))}, t + ms(600));
    EXPECT_EQ(f.flow.screen(), Screen::GameOver) << "реплей с итога — назад на итог";
    EXPECT_EQ(f.flow.game()->summary().duration_ms, result.duration_ms);
    EXPECT_EQ(f.profile.runs.size(), 1U) << "реплей в историю не идёт";
    EXPECT_EQ(count_of<RunFinished>(f.flow.take_events()), 0);
}

TEST(Flow, NoReplayButtonWithoutRecording) {
    Fixture f;
    f.profile.settings.replays = false;  // запись реплеев выключена (D-45)
    const Nanoseconds start = f.start_game(kT0);
    f.send({key(Key::Escape, start)}, start);
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    EXPECT_FALSE(f.flow.replay_offered());
    const Vec2 replay = center_of(ResultButton::Replay, true);
    const Nanoseconds t = start + kResultButtonsDelay;
    f.send({click_at(replay.x, replay.y, t)}, t);
    EXPECT_EQ(f.flow.screen(), Screen::GameOver) << "кнопки «Реплей» нет";
}

TEST(Flow, EscEndsAttemptAndRecordsIt) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    f.send({key(Key::Escape, start + ms(1500))}, start + ms(1505));
    ASSERT_EQ(f.flow.screen(), Screen::GameOver);
    ASSERT_EQ(f.profile.runs.size(), 1U);
    const GameSummary& s = f.profile.runs.back().summary;
    EXPECT_EQ(s.end, EndReason::GaveUp);
    EXPECT_EQ(s.duration_ms, 1500);
    EXPECT_EQ(s.options, preset_options(1, f.menu.settings));
    ASSERT_TRUE(f.flow.last_run().has_value());
    EXPECT_EQ(f.flow.last_run().value_or(RunFinished{}).record.when.year, 2026);
}

TEST(Flow, RestartDoesNotRecordRun) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    f.send({click_at(5, 5, start + ms(100))}, start + ms(100));
    f.send({key(Key::R, start + ms(200))}, start + ms(200));
    EXPECT_EQ(f.flow.screen(), Screen::Countdown);
    EXPECT_TRUE(f.profile.runs.empty());
    EXPECT_EQ(count_of<RunFinished>(f.flow.take_events()), 0);
    f.flow.update(start + ms(200) + kCountdown, {});
    ASSERT_EQ(f.flow.screen(), Screen::Game);
    EXPECT_EQ(f.flow.game()->shots(), 0) << "новый замер — с нуля";
}

TEST(Flow, MenuKeyRecordsRunOnce) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    f.send({key(Key::M, start + ms(100)), key(Key::M, start + ms(101))}, start + ms(105));
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    EXPECT_EQ(f.profile.runs.size(), 1U);
    EXPECT_EQ(f.menu.keys.size(), 0U) << "вторая M — уже после смены экрана";
    const std::vector<FlowEvent> events = f.flow.take_events();
    EXPECT_EQ(count_of<RunFinished>(events), 1);
}

TEST(Flow, LivesRunOutGoesToGameOverAndRecords) {
    Fixture f;
    f.menu.settings.lives = 5;
    const Nanoseconds start = f.start_game(kT0);
    std::vector<Input> misses;
    misses.reserve(6);
    for (int i = 0; i < 6; ++i)
        misses.emplace_back(click_at(5, 5, start + ms(100) + ms(static_cast<Nanoseconds>(i))));
    f.send(misses, start + ms(110));
    EXPECT_EQ(f.flow.screen(), Screen::GameOver);
    EXPECT_EQ(f.flow.game()->shots(), 5) << "шестой щелчок — уже не игре";
    EXPECT_EQ(f.profile.runs.size(), 1U);
    f.flow.update(start + ms(200), {});
    EXPECT_EQ(f.profile.runs.size(), 1U) << "запись — один раз";
    f.send({key(Key::R, start + ms(300))}, start + ms(300));
    EXPECT_EQ(f.flow.screen(), Screen::Countdown);
}

TEST(Flow, HitEventsAndAchievements) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    const std::vector<FlowEvent> started = f.flow.take_events();
    ASSERT_EQ(count_of<ScreenChanged>(started), 2) << "меню → отсчёт → игра";
    f.flow.update(start + ms(15), {});
    f.flow.frame_presented(start + ms(15), start + ms(16));
    const Vec2 c = f.flow.game()->target().center();
    f.send({click_at(c.x, c.y, start + ms(100))}, start + ms(105));
    std::vector<FlowEvent> events = f.flow.take_events();
    ASSERT_GE(events.size(), 3U);
    ASSERT_TRUE(std::holds_alternative<GameEvent>(events[0]));
    EXPECT_EQ(std::get<GameEvent>(events[0]).reaction, ms(84));
    // В яблочко (точность 1) и Молниеносно (84 мс).
    EXPECT_EQ(std::get<AchievementUnlocked>(events[1]).id, 1);
    EXPECT_EQ(std::get<AchievementUnlocked>(events[2]).id, 2);
    f.send({key(Key::Escape, start + ms(200))}, start + ms(200));
    events = f.flow.take_events();
    // Первый замер — достижение по итогу, затем запись замера и смена экрана.
    ASSERT_EQ(events.size(), 3U);
    EXPECT_EQ(std::get<AchievementUnlocked>(events[0]).id, 0);
    EXPECT_EQ(std::get<RunFinished>(events[1]).record.summary.hits, 1);
    EXPECT_TRUE(std::get<RunFinished>(events[1]).new_best) << "первый замер набора — рекорд";
    EXPECT_EQ(std::get<ScreenChanged>(events[2]).to, Screen::GameOver);
}

TEST(Flow, MenuGetsKeysAndWheel) {
    Fixture f;
    f.send({key(Key::Escape, kT0), WheelInput{.y = -1, .time = kT0}}, kT0);
    ASSERT_EQ(f.menu.keys.size(), 1U);
    EXPECT_EQ(f.menu.keys[0].key, Key::Escape);
    ASSERT_EQ(f.menu.wheels.size(), 1U);
    EXPECT_FLOAT_EQ(f.menu.wheels[0].y, -1);
}

TEST(Flow, WheelAndArrowsDoNotTouchRun) {
    Fixture f;
    const Nanoseconds start = f.start_game(kT0);
    f.send({WheelInput{.y = 1, .time = start + ms(10)}, key(Key::Up, start + ms(11)),
            key(Key::PageDown, start + ms(12))},
           start + ms(20));
    EXPECT_EQ(f.flow.screen(), Screen::Game);
    EXPECT_EQ(f.flow.game()->shots(), 0);
    EXPECT_TRUE(f.menu.wheels.empty());
}

// ---- Замер здоровья (D-88, D-96) ----

// Паузы замера здоровья — нижняя граница: 1 с (ScriptedRandom без чисел).
std::unique_ptr<Random> lowest(std::uint64_t /*seed*/) {
    return std::make_unique<ScriptedRandom>();
}

struct HealthFixture {
    Profile profile;
    ScriptedRandom seeds;
    FakeMenu menu;
    Flow flow{profile, seeds, menu, lowest,
              [] { return LocalTime{.year = 2026, .month = 10, .day = 22, .hour = 20}; }};
};

TEST(Flow, HealthRunIsASessionNotAHistoryRun) {
    HealthFixture f;
    f.profile.settings.health_series = 3;
    f.flow.set_health_hardware("ПК; 144 Гц", true);
    HealthSurvey q;
    q.sleep_hours = 7.0;
    f.flow.start_health(HealthProtocol::Short, q, kT0);
    EXPECT_TRUE(f.flow.health_running());
    EXPECT_EQ(f.flow.screen(), Screen::Countdown);
    const Nanoseconds start = kT0 + kCountdown;
    f.flow.update(start, {});
    ASSERT_EQ(f.flow.screen(), Screen::Game);
    ASSERT_NE(f.flow.game(), nullptr);
    // Ответ через 150 мс — «Молниеносно» за замер здоровья не даётся.
    f.flow.frame_presented(start + ms(1000), start + ms(1000));
    f.flow.input(
        std::vector<Input>{ClickInput{.position = {10, 10}, .time = start + ms(1150), .raw = true}},
        start + ms(1200));
    f.flow.health_disturbed(true, false);
    // Кадров больше не было: провалы по таймауту досчитываются за один
    // кадр, последний — на 187,15 с, следующий сигнал — после конца.
    f.flow.update(start + ms(190'000), {});
    EXPECT_EQ(f.flow.screen(), Screen::Menu) << "сразу в меню, без итога";
    EXPECT_FALSE(f.flow.health_running());
    const std::vector<FlowEvent> events = f.flow.take_events();
    EXPECT_EQ(count_of<RunFinished>(events), 0);
    EXPECT_EQ(count_of<AchievementUnlocked>(events), 0);
    EXPECT_EQ(count_of<GameEvent>(events), 0) << "ни звука, ни эффектов (D-96)";
    EXPECT_TRUE(f.profile.runs.empty());
    const std::optional<HealthSession> s = f.flow.take_health();
    ASSERT_TRUE(s.has_value());
    const HealthSession session = s.value_or(HealthSession{});
    EXPECT_EQ(session.when.hour, 20);
    EXPECT_EQ(session.protocol, HealthProtocol::Short);
    EXPECT_EQ(session.series, 3);
    EXPECT_EQ(session.hardware, "ПК; 144 Гц");
    EXPECT_TRUE(session.complete);
    EXPECT_TRUE(session.raw_input);
    EXPECT_TRUE(session.focus_lost);
    EXPECT_FALSE(session.resized);
    EXPECT_EQ(session.survey, q);
    ASSERT_FALSE(session.probes.empty());
    EXPECT_EQ(session.probes.front().kind, ProbeKind::Response);
    EXPECT_TRUE(session.probes.front().raw);
    EXPECT_FALSE(f.flow.take_health()) << "сессия отдаётся один раз";
}

TEST(Flow, HealthEscapeIsAnInterruptedSessionAndMInCountdownIsNone) {
    HealthFixture f;
    f.flow.start_health(HealthProtocol::Long, std::nullopt, kT0);
    f.flow.update(kT0 + kCountdown, {});
    f.flow.input(std::vector<Input>{key(Key::Escape, kT0 + kCountdown + ms(5'000))},
                 kT0 + kCountdown + ms(5'000));
    EXPECT_EQ(f.flow.screen(), Screen::Menu);
    const std::optional<HealthSession> taken = f.flow.take_health();
    ASSERT_TRUE(taken.has_value());
    const HealthSession s = taken.value_or(HealthSession{});
    EXPECT_FALSE(s.complete);
    EXPECT_EQ(s.protocol, HealthProtocol::Long);
    EXPECT_FALSE(s.survey);
    // M и Esc в отсчёте — назад без сессии.
    for (const Key k : {Key::M, Key::Escape}) {
        f.flow.start_health(HealthProtocol::Short, std::nullopt, kT0 + ms(20'000));
        f.flow.input(std::vector<Input>{key(k, kT0 + ms(20'100))}, kT0 + ms(20'100));
        EXPECT_EQ(f.flow.screen(), Screen::Menu);
        EXPECT_FALSE(f.flow.health_running());
        EXPECT_FALSE(f.flow.take_health());
    }
    // Обычный замер после здоровья — снова обычный.
    f.flow.input(std::vector<Input>{click_at(500, 50, kT0 + ms(30'000))}, kT0 + ms(30'000));
    f.flow.update(kT0 + ms(30'000) + kCountdown, {});
    ASSERT_NE(f.flow.game(), nullptr);
    EXPECT_FALSE(f.flow.game()->health());
}

}  // namespace
}  // namespace aim::core
