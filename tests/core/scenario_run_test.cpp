// Ход сценария (D-97): условие этапа, повтор и попытки, случайный
// вариант, простой сценарий не трогает генератор.

#include "core/scenario_run.h"

#include <gtest/gtest.h>

#include <vector>

#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

// Встроенный «Стрейф» (D-103).
constexpr int kStrafePreset = 13;

// Замер с опциями options: точность accuracy, попаданий hits, медиана
// чистой реакции median.
RunRecord run(const MeasureOptions& options, double accuracy, int hits, double median) {
    RunRecord r;
    r.summary.options = options;
    r.summary.accuracy = accuracy;
    r.summary.hits = hits;
    r.summary.shots = hits;
    r.summary.median_net_ms = median;
    return r;
}

TEST(ScenarioRun, CheckStageByConditions) {
    Stage s;
    const MeasureOptions classic = preset_options(1, {});
    EXPECT_TRUE(check_stage(s, run(classic, 0, 0, 0).summary).passed()) << "без условия — пройден";
    s.pass_accuracy = 80;
    EXPECT_TRUE(check_stage(s, run(classic, 80, 8, 300).summary).passed());
    EXPECT_TRUE(check_stage(s, run(classic, 79.9, 8, 300).summary).accuracy_failed);
    s.pass_reaction_ms = 300;
    const StageResult both = check_stage(s, run(classic, 50, 5, 301).summary);
    EXPECT_TRUE(both.accuracy_failed);
    EXPECT_TRUE(both.reaction_failed);
    EXPECT_TRUE(check_stage(s, run(classic, 100, 0, 0).summary).reaction_failed) << "реакций нет";
    // У наведения точности нет — условие не к нему.
    MeasureOptions hover = classic;
    hover.action = Action::Hover;
    EXPECT_FALSE(check_stage(s, run(hover, 0, 5, 250).summary).accuracy_failed);
}

TEST(ScenarioRun, SimpleScenarioIsOneRunWithoutTouchingRandom) {
    ScenarioRun r({stage_of(preset_options(2, {}))});
    EXPECT_FALSE(r.composite());
    ScriptedRandom rng;
    rng.ints({7});  // не должно уйти
    r.restart(rng);
    EXPECT_EQ(r.options(), normalized(preset_options(2, {})));
    r.finish(run(r.options(), 10, 1, 900));
    EXPECT_EQ(r.next(), ScenarioRun::Next::Done);
    EXPECT_TRUE(r.passed());
    EXPECT_EQ(rng.between(0, 10), 7) << "генератор не тронут";
}

TEST(ScenarioRun, StagesRepeatUntilPassOrAttemptsRunOut) {
    const Stage warmup = stage_of(preset_options(0, {}));
    Stage aim = stage_of(preset_options(1, {}));
    aim.variants.push_back(preset_options(4, {}));
    aim.pass_accuracy = 80;
    aim.attempts = 2;
    const Stage last = stage_of(preset_options(5, {}));
    ScenarioRun r({warmup, aim, last});
    EXPECT_TRUE(r.composite());
    ScriptedRandom rng;
    rng.ints({1, 0});  // вариант второго этапа: «Флик», затем «Классика»
    r.restart(rng);
    EXPECT_EQ(r.stage(), 0);
    EXPECT_EQ(r.attempts(), 1);
    r.finish(run(r.options(), 10, 1, 500));
    EXPECT_EQ(r.next(), ScenarioRun::Next::Stage) << "без условия — дальше при любом итоге";
    EXPECT_EQ(r.stages_passed(), 1);
    r.advance(rng);
    EXPECT_EQ(r.stage(), 1);
    EXPECT_EQ(r.attempt(), 1);
    EXPECT_EQ(r.attempts(), 2);
    EXPECT_EQ(r.options(), normalized(preset_options(4, {})));
    r.finish(run(r.options(), 70, 7, 300));
    EXPECT_TRUE(r.last().value_or(StageResult{}).accuracy_failed);
    EXPECT_EQ(r.next(), ScenarioRun::Next::Repeat);
    EXPECT_FALSE(r.retry().has_value());
    r.advance(rng);
    EXPECT_EQ(r.attempt(), 2);
    EXPECT_TRUE(r.retry().value_or(StageResult{}).accuracy_failed) << "почему повтор";
    EXPECT_EQ(r.options(), normalized(preset_options(1, {}))) << "повтор — вариант заново";
    r.finish(run(r.options(), 60, 6, 300));
    EXPECT_EQ(r.next(), ScenarioRun::Next::Done) << "попытки кончились";
    EXPECT_FALSE(r.passed());
    EXPECT_EQ(r.stages_passed(), 1);
    EXPECT_EQ(r.runs().size(), 3U);
    r.advance(rng);
    EXPECT_EQ(r.stage(), 1) << "после конца — ничего";

    // Заново: с первого этапа, замеры забыты; второй этап пройден — третий.
    r.restart(rng);
    EXPECT_TRUE(r.runs().empty());
    r.finish(run(r.options(), 0, 0, 0));
    r.advance(rng);
    r.finish(run(r.options(), 90, 9, 300));
    EXPECT_EQ(r.next(), ScenarioRun::Next::Stage);
    r.advance(rng);
    EXPECT_EQ(r.stage(), 2);
    r.finish(run(r.options(), 0, 0, 0));
    EXPECT_EQ(r.next(), ScenarioRun::Next::Done);
    EXPECT_TRUE(r.passed());
    EXPECT_EQ(r.stages_passed(), 3);
}

// ---- «Усложнять» (D-100) ----

// Этап «Классики» с правилом: жизнь цели 1000 → 400 мс за 4 ступени,
// условие — точность не ниже 80 %.
Stage adaptive_stage() {
    Stage s = stage_of(preset_options(1, {}));
    s.pass_accuracy = 80;
    s.attempts = 2;
    s.adapt = {.option = AdaptOption::Lifetime, .easy = 1000, .hard = 400, .steps = 4};
    return s;
}

TEST(ScenarioRun, AdaptiveStageClimbsByStaircase) {
    ScenarioRun r({adaptive_stage()});
    EXPECT_TRUE(r.composite()) << "этап с правилом — не простой замер";
    ScriptedRandom rng;
    r.restart(rng);
    EXPECT_EQ(r.step(), 1);
    EXPECT_EQ(r.options().lifetime_ms, 1000);
    // Два успеха — ступень 2: следующий замер — с жизнью 800 мс.
    r.finish(run(r.options(), 90, 9, 300));
    EXPECT_EQ(r.runs().back().step, 1);
    EXPECT_EQ(r.runs().back().step_after, 1);
    r.restart(rng);
    r.finish(run(r.options(), 90, 9, 300));
    EXPECT_EQ(r.runs().back().step_after, 2);
    r.restart(rng);
    EXPECT_EQ(r.step(), 2);
    EXPECT_EQ(r.options().lifetime_ms, 800);
    // Неудача — легче; повтор этапа — уже на ступени 1.
    r.finish(run(r.options(), 50, 5, 300));
    EXPECT_EQ(r.runs().back().step, 2);
    EXPECT_EQ(r.runs().back().step_after, 1);
    ASSERT_EQ(r.next(), ScenarioRun::Next::Repeat);
    r.advance(rng);
    EXPECT_EQ(r.options().lifetime_ms, 1000);
    // Лучшая — высшая ступень с успехом: на второй успеха не было.
    EXPECT_EQ(r.adapt().front().best, 1);
    EXPECT_EQ(r.adapt().front().rule, adapt_rule_key(adaptive_stage().adapt));
}

TEST(ScenarioRun, StepsFromProfileAndForeignOnesStartOver) {
    const Stage stage = adaptive_stage();
    const AdaptState saved{.step = 3, .streak = 1, .best = 3, .rule = adapt_rule_key(stage.adapt)};
    ScenarioRun r({stage, stage_of(preset_options(2, {}))}, {saved});
    ScriptedRandom rng;
    r.restart(rng);
    EXPECT_EQ(r.step(), 3);
    EXPECT_EQ(r.options().lifetime_ms, 600);
    ASSERT_EQ(r.adapt().size(), 2U);
    EXPECT_TRUE(r.adapt()[1].rule.empty()) << "у этапа без правила ступени нет";
    // Ступень по другому правилу — заново с первой.
    const AdaptState other{.step = 3, .streak = 0, .best = 3, .rule = "size:40:20:5"};
    ScenarioRun fresh({stage}, {other});
    fresh.restart(rng);
    EXPECT_EQ(fresh.step(), 1);
}

TEST(ScenarioRun, AdaptSuccessWithoutCondition) {
    Stage s = stage_of(preset_options(1, {}));
    const MeasureOptions classic = preset_options(1, {});
    EXPECT_TRUE(adapt_success(s, run(classic, kAdaptAccuracy, 8, 900).summary));
    EXPECT_FALSE(adapt_success(s, run(classic, kAdaptAccuracy - 1, 8, 300).summary));
    // У наведения точности нет — медиана.
    MeasureOptions hover = classic;
    hover.action = Action::Hover;
    EXPECT_TRUE(adapt_success(s, run(hover, 0, 5, kAdaptReactionMs).summary));
    EXPECT_FALSE(adapt_success(s, run(hover, 0, 5, kAdaptReactionMs + 1).summary));
    // С условием — оно.
    s.pass_reaction_ms = 300;
    EXPECT_FALSE(adapt_success(s, run(classic, 100, 8, 350).summary));
}

// Замер стрейфа (D-103): выстрелов и реакций нет, удержание hold, %.
RunRecord strafe_run(double hold) {
    RunRecord r = run(preset_options(kStrafePreset, {}), 0, 0, 0);
    r.summary.hold_pct = hold;
    return r;
}

TEST(ScenarioRun, StrafeIsJudgedByHoldOnly) {
    // Удержание (D-106) — у стрейфа; точность и реакция к нему не относятся.
    ASSERT_TRUE(hold_applies(preset_options(kStrafePreset, {})));
    Stage s = stage_of(preset_options(kStrafePreset, {}));
    s.pass_accuracy = 80;
    s.pass_reaction_ms = 300;
    EXPECT_FALSE(has_condition(s)) << "ни одно условие не к стрейфу";
    EXPECT_TRUE(check_stage(s, strafe_run(10).summary).passed());
    s.pass_hold = 75;
    EXPECT_TRUE(has_condition(s));
    EXPECT_TRUE(check_stage(s, strafe_run(75).summary).passed());
    const StageResult low = check_stage(s, strafe_run(74.9).summary);
    EXPECT_TRUE(low.hold_failed);
    EXPECT_FALSE(low.accuracy_failed);
    EXPECT_FALSE(low.reaction_failed);
    // У прочих удержания нет.
    const MeasureOptions classic = preset_options(1, {});
    EXPECT_FALSE(hold_applies(classic));
    Stage c = stage_of(classic);
    c.pass_hold = 75;
    EXPECT_FALSE(has_condition(c));
    EXPECT_FALSE(check_stage(c, run(classic, 50, 5, 300).summary).hold_failed);
}

TEST(ScenarioRun, AdaptSuccessOfStrafeByHold) {
    // Без условия — удержание kAdaptHold; этап с условием, которое к
    // варианту замера не относится, судится так же.
    Stage s = stage_of(preset_options(kStrafePreset, {}));
    EXPECT_TRUE(adapt_success(s, strafe_run(kAdaptHold).summary));
    EXPECT_FALSE(adapt_success(s, strafe_run(kAdaptHold - 1).summary));
    s.pass_accuracy = 50;
    EXPECT_FALSE(adapt_success(s, strafe_run(kAdaptHold - 1).summary));
    s.pass_hold = 50;
    EXPECT_TRUE(adapt_success(s, strafe_run(60).summary)) << "условие этапа — оно";
    // Выбор «Усложнять» у стрейфа без условия ставит удержание.
    Stage fresh = stage_of(preset_options(kStrafePreset, {}));
    set_default_condition(fresh);
    EXPECT_EQ(fresh.pass_hold, kAdaptHold);
    EXPECT_EQ(fresh.pass_accuracy, 0);
    EXPECT_EQ(fresh.pass_reaction_ms, 0);
    // Правило у стрейфа — дальность; условие — удержание.
    const MeasureOptions o = preset_options(kStrafePreset, {});
    ASSERT_TRUE(adapt_applies(AdaptOption::Range, o));
    Stage ramp = stage_of(o);
    set_adaptation(ramp, AdaptOption::Range, o);
    EXPECT_TRUE(ramp.adapt.active());
    EXPECT_EQ(ramp.pass_hold, kAdaptHold);
}

TEST(ScenarioRun, EmptyPlanIsDefaultStage) {
    const ScenarioRun r({});
    EXPECT_EQ(r.stages(), 1);
    EXPECT_FALSE(r.composite());
    EXPECT_EQ(r.options(), normalized(MeasureOptions{}));
}

}  // namespace
}  // namespace aim::core
