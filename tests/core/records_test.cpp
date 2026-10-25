// Рекорд и среднее за N — по набору параметров (D-38), главная мера набора,
// порог D-13 для реакции.

#include "core/records.h"

#include <gtest/gtest.h>

#include <vector>

namespace aim::core {
namespace {

RunRecord run(const MeasureOptions& o, int score, double median_ms = 300, int shots = 30) {
    RunRecord r;
    r.summary.options = normalized(o);
    r.summary.score = score;
    r.summary.shots = shots;
    r.summary.hits = shots;
    r.summary.accuracy = 100;
    r.summary.median_reaction_ms = median_ms;
    r.summary.avg_reaction_ms = median_ms;
    // Без вычета: чистая — как измеренная (D-75).
    r.summary.median_net_ms = median_ms;
    r.summary.avg_net_ms = median_ms;
    return r;
}

TEST(Records, KeyDependsOnlyOnRelevantOptions) {
    const MeasureOptions a = preset_options(0, {});
    MeasureOptions b = a;
    b.target_size = 60;  // у смены цвета размера нет
    b.lives = 3;         // окончание по времени — без жизней
    EXPECT_EQ(options_key(a), options_key(b));
    const MeasureOptions c = preset_options(1, {});
    MeasureOptions d = c;
    d.lifetime_ms = 1100;
    EXPECT_NE(options_key(c), options_key(d));
    EXPECT_EQ(options_key(a), "screen;time=60");
    EXPECT_EQ(options_key(c), "target;click;left;still;grow;bombs;size=40;life=1000;lives=15");
}

TEST(Records, BestAndAverageOfLastN) {
    const MeasureOptions classic = preset_options(1, {});
    const MeasureOptions flick = preset_options(4, {});
    std::vector<RunRecord> runs;
    for (const int score : {10, 50, 20, 30, 40, 60})
        runs.push_back(run(classic, score));
    runs.push_back(run(flick, 999));
    const ComboStats st = combo_stats(runs, classic, 5);
    EXPECT_EQ(st.runs, 6);
    ASSERT_TRUE(st.best.has_value());
    EXPECT_EQ(runs[st.best.value_or(0)].summary.score, 60);
    EXPECT_EQ(st.average.runs, 5);
    EXPECT_DOUBLE_EQ(st.average.primary.value_or(0), 40) << "50, 20, 30, 40, 60";
    EXPECT_EQ(st.last, 5U);
    const std::vector<double> recent = recent_primary(runs, classic, 3);
    EXPECT_EQ(recent, (std::vector<double>{30, 40, 60}));
}

TEST(Records, ScreenBestIsLowestMedianFromTwentyShots) {
    const MeasureOptions screen = preset_options(0, {});
    std::vector<RunRecord> runs{run(screen, 0, 150, 5), run(screen, 0, 280), run(screen, 0, 260),
                                run(screen, 0, 300)};
    const ComboStats st = combo_stats(runs, screen, 50);
    ASSERT_TRUE(st.best.has_value());
    EXPECT_DOUBLE_EQ(runs[st.best.value_or(0)].summary.median_reaction_ms, 260)
        << "150 — из 5 выстрелов";
    EXPECT_DOUBLE_EQ(st.average.primary.value_or(0), (150 + 280 + 260 + 300) / 4.0)
        << "в среднее идут все замеры";
    EXPECT_TRUE(lower_is_better(screen));
    EXPECT_TRUE(lower_is_better(preset_options(7, {}))) << "звук — тоже по медиане (D-85)";
}

TEST(Records, StrafeBestIsHighestHoldWithoutShots) {
    // Стрейф (D-103): главная мера — доля удержания, больше — лучше; в
    // рекорд — с оценёнными заходами, без порога выстрелов.
    const MeasureOptions strafe = preset_options(13, {});
    ASSERT_EQ(primary_of(strafe), Primary::Hold);
    EXPECT_FALSE(lower_is_better(strafe));
    const auto held = [&](double pct, int tracked, int expired) {
        RunRecord r;
        r.summary.options = normalized(strafe);
        r.summary.hold_pct = pct;
        r.summary.tracked = tracked;
        r.summary.expired = expired;
        return r;
    };
    std::vector<RunRecord> runs{held(55.0, 2, 1), held(80.0, 3, 0), held(0.0, 0, 0),
                                held(70.0, 2, 1)};
    EXPECT_FALSE(counts_for_record(runs[2].summary)) << "заходов не было";
    const ComboStats st = combo_stats(runs, strafe, 50);
    ASSERT_TRUE(st.best);
    EXPECT_EQ(st.best, 1U);
    EXPECT_DOUBLE_EQ(st.average.primary.value_or(0), (55.0 + 80.0 + 70.0) / 3)
        << "без заходов — не в среднем";
    EXPECT_EQ(recent_primary(runs, strafe, 10), (std::vector<double>{55.0, 80.0, 70.0}));
}

TEST(Records, DecisionIsMedianMinusSimpleRecord) {
    // Выбор кнопки (D-84): решение — медиана замера минус рекорд замера на
    // цвет с теми же опциями, но кнопкой «любая».
    MeasureOptions simple = preset_options(0, {});
    simple.cue = true;
    MeasureOptions choice = simple;
    choice.choice = Buttons::Two;
    const RunRecord mine = run(choice, 0, 410);
    std::vector<RunRecord> runs{run(choice, 0, 380), run(preset_options(0, {}), 0, 200)};
    EXPECT_FALSE(decision_ms(runs, mine.summary)) << "рекорда с подсказкой и «любой» нет";
    runs.push_back(run(simple, 0, 300));
    runs.push_back(run(simple, 0, 280));
    runs.push_back(run(simple, 0, 150, 5));  // из 5 выстрелов — не рекорд
    EXPECT_DOUBLE_EQ(decision_ms(runs, mine.summary).value_or(0), 130.0);
    EXPECT_FALSE(decision_ms(runs, run(simple, 0, 290).summary)) << "не выбор";
    RunRecord empty = mine;
    empty.summary.hits = 0;
    EXPECT_FALSE(decision_ms(runs, empty.summary)) << "без реакций";
}

TEST(Records, ReactionAverageSkipsRunsWithoutReactions) {
    // D-59: замер реакции без реакций (сразу Esc) в среднее не входит; если
    // других нет — среднего нет. У очков — как было.
    const MeasureOptions screen = preset_options(0, {});
    const RunRecord empty = run(screen, 0, 0, 0);
    std::vector<RunRecord> runs{run(screen, 0, 240), empty};
    ComboStats st = combo_stats(runs, screen, 50);
    EXPECT_EQ(st.average.runs, 2);
    EXPECT_DOUBLE_EQ(st.average.primary.value_or(0), 240);
    // График — тоже без него: медиана пустого замера — не 0 мс.
    EXPECT_EQ(recent_primary(runs, screen, 10), std::vector<double>{240});
    runs = {empty};
    st = combo_stats(runs, screen, 50);
    EXPECT_FALSE(st.average.primary.has_value());
    EXPECT_TRUE(recent_primary(runs, screen, 10).empty());
    const MeasureOptions classic = preset_options(1, {});
    runs = {run(classic, 100), run(classic, 0, 0, 0)};
    EXPECT_DOUBLE_EQ(combo_stats(runs, classic, 50).average.primary.value_or(-1), 50)
        << "очки — по всем замерам";
    EXPECT_EQ(recent_primary(runs, classic, 10), (std::vector<double>{100, 0}));
}

TEST(Records, AllCombosFreshFirst) {
    const MeasureOptions a = preset_options(1, {});
    const MeasureOptions b = preset_options(3, {});
    const std::vector<RunRecord> runs{run(a, 1), run(b, 2), run(a, 3)};
    const std::vector<ComboStats> all = all_combo_stats(runs, 50);
    ASSERT_EQ(all.size(), 2U);
    EXPECT_EQ(all[0].key, options_key(a));
    EXPECT_EQ(all[1].key, options_key(b));
    EXPECT_TRUE(all_combo_stats({}, 50).empty());
}

TEST(Records, ScenarioPageRunsAndBestTen) {
    // Страница сценария (D-90): замеры набора — свежие первыми; лучшие — до
    // count годных в рекорд, лучший первым, из равных — раньше сыгранный.
    const MeasureOptions screen = preset_options(0, {});
    const MeasureOptions classic = preset_options(1, {});
    const std::vector<RunRecord> runs{run(screen, 0, 280),    run(classic, 5),
                                      run(screen, 0, 150, 5), run(screen, 0, 260),
                                      run(screen, 0, 280),    run(screen, 0, 300)};
    EXPECT_EQ(combo_runs(runs, screen), (std::vector<std::size_t>{5, 4, 3, 2, 0}));
    EXPECT_EQ(best_runs(runs, screen, 10), (std::vector<std::size_t>{3, 0, 4, 5}))
        << "150 — из 5 выстрелов, не в рекорде";
    EXPECT_EQ(best_runs(runs, screen, 2), (std::vector<std::size_t>{3, 0}));
    EXPECT_EQ(best_runs(runs, screen, 1).front(), combo_stats(runs, screen, 50).best.value_or(99))
        << "первый из лучших — рекорд";
    EXPECT_TRUE(best_runs(runs, preset_options(4, {}), 10).empty());
}

}  // namespace
}  // namespace aim::core
