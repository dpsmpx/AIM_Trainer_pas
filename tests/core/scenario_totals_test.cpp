// Итоги составных сценариев (D-97): итог по замерам хода, строка файла
// profileN_scenario_runs.csv туда и обратно, испорченные строки, рекорд
// сценария по ключу.

#include "core/scenario_totals.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/scenario_file.h"

namespace aim::core {
namespace {

// Замер этапа stage: попаданий hits из shots, чистые реакции net, длительность ms.
StageRun stage_run(int stage, int hits, int shots, std::vector<double> net, int ms) {
    StageRun r;
    r.stage = stage;
    r.run.summary.hits = hits;
    r.run.summary.shots = shots;
    r.run.summary.net_ms = std::move(net);
    r.run.summary.duration_ms = ms;
    return r;
}

std::vector<Stage> plan() {
    Stage aim = stage_of(preset_options(1, {}));
    aim.pass_accuracy = 80;
    return {stage_of(preset_options(0, {})), aim};
}

TEST(ScenarioTotals, TotalOverAllRunsOfThePass) {
    const std::vector<StageRun> runs{stage_run(0, 3, 3, {300, 250, 280}, 9000),
                                     stage_run(1, 1, 4, {400}, 20'000),
                                     stage_run(1, 4, 5, {200, 210, 220, 230}, 21'000)};
    const ScenarioTotal t = scenario_total(plan(), runs, 2, true);
    EXPECT_EQ(t.key, scenario_key(plan()));
    EXPECT_TRUE(t.passed);
    EXPECT_EQ(t.stages, 2);
    EXPECT_EQ(t.stages_passed, 2);
    EXPECT_EQ(t.runs, 3);
    EXPECT_EQ(t.hits, 8);
    EXPECT_EQ(t.shots, 12);
    EXPECT_NEAR(t.accuracy, 66.667, 1e-3);
    EXPECT_EQ(t.median_net_ms, 240.0) << "медиана всех попаданий, а не медиана медиан";
    EXPECT_EQ(t.play_ms, 50'000);
    const ScenarioTotal none = scenario_total(plan(), {stage_run(0, 0, 2, {}, 5000)}, 0, false);
    EXPECT_FALSE(none.median_net_ms.has_value());
    EXPECT_EQ(none.accuracy, 0.0);
}

TEST(ScenarioTotals, LineRoundTripAndBrokenLines) {
    ScenarioTotal t =
        scenario_total(plan(), {stage_run(0, 3, 4, {250.04, 260, 270}, 9000)}, 1, false);
    t.when = {.year = 2026, .month = 10, .day = 22, .hour = 21, .minute = 5, .second = 9};
    t.scenario = 12;
    const std::string line = scenario_run_line(t);
    EXPECT_EQ(line, "2026-10-22,21:05:09,12," + t.key + ",0,2,1,1,3,4,75.0,260.0,9000");
    EXPECT_EQ(parse_scenario_run_line(line), t);
    ScenarioTotal empty = t;
    empty.median_net_ms.reset();
    EXPECT_EQ(parse_scenario_run_line(scenario_run_line(empty)), empty) << "реакций нет — пусто";

    const std::string text =
        scenario_runs_header("\r\n") + line + "\r\n" +
        "2026-10-22,21:05:09,12,XYZ,0,2,1,1,3,4,75.0,260.0,9000\n" +  // ключ
        "2026-10-22,21:05:09,12," + t.key + ",1,2,1,1,3,4,75,260,9000\n" +  // пройден, а этап нет
        "2026-10-22,21:05:09,12," + t.key + ",0,2,1,1,3,4,175,260,9000\n" +  // точность
        "2026-10-22,21:05:09,12," + t.key + ",0,2,1,0,3,4,75,260,9000\n" +   // замеров 0
        "что-то\n" + line + "\n";
    std::size_t skipped = 0;
    const std::vector<ScenarioTotal> read = read_scenario_runs(text, &skipped);
    EXPECT_EQ(skipped, 5U);
    ASSERT_EQ(read.size(), 2U);
    EXPECT_EQ(read[1], t);
    EXPECT_EQ(scenario_runs_file_name(3), "profile3_scenario_runs.csv");
}

TEST(ScenarioTotals, RecordIsBestPassedOfTheKey) {
    const std::string key = scenario_key(plan());
    std::vector<ScenarioTotal> totals(5);
    for (ScenarioTotal& t : totals) {
        t.key = key;
        t.passed = true;
        t.stages = t.stages_passed = 2;
    }
    totals[0].median_net_ms = 260;
    totals[1].median_net_ms = 230;
    totals[1].passed = false;  // не пройден — не рекорд
    totals[2].median_net_ms = 240;
    totals[3].median_net_ms = 240;  // равный — позже
    totals[4].median_net_ms = 100;
    totals[4].key = "0000000000000000";  // другой сценарий
    EXPECT_EQ(scenario_record(totals, key), 2U);
    EXPECT_EQ(scenario_record(totals, "ffffffffffffffff"), std::nullopt);
    const ScenarioCounts c = scenario_counts(totals, key);
    EXPECT_EQ(c.runs, 4);
    EXPECT_EQ(c.passed, 3);
}

}  // namespace
}  // namespace aim::core
