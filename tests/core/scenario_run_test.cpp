// Ход сценария (D-97): условие этапа, повтор и попытки, случайный
// вариант, простой сценарий не трогает генератор.

#include "core/scenario_run.h"

#include <gtest/gtest.h>

#include <vector>

#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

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

TEST(ScenarioRun, EmptyPlanIsDefaultStage) {
    const ScenarioRun r({});
    EXPECT_EQ(r.stages(), 1);
    EXPECT_FALSE(r.composite());
    EXPECT_EQ(r.options(), normalized(MeasureOptions{}));
}

}  // namespace
}  // namespace aim::core
