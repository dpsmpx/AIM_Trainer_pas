// Профиль: настройки, свои и предустановленные сценарии, закреплённые и
// выбранный, итог замера — история, рекорд набора параметров и достижения
// (D-13, D-37, D-38, D-65, D-109).

#include "core/profile.h"

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

namespace aim::core {
namespace {

// Свой сценарий с именем name и этапами stages.
Scenario own(std::string name, std::vector<Stage> stages = {Stage{}}) {
    Scenario s;
    s.name = std::move(name);
    s.stages = std::move(stages);
    return s;
}

RunRecord run_of(const MeasureOptions& options, int score, int shots = 30, int hits = 25,
                 double median_ms = 300) {
    RunRecord r;
    r.summary.options = normalized(options);
    r.summary.score = score;
    r.summary.shots = shots;
    r.summary.hits = hits;
    r.summary.accuracy = shots > 0 ? 100.0 * hits / shots : 0;
    r.summary.median_reaction_ms = median_ms;
    r.summary.avg_reaction_ms = median_ms;
    // Без вычета: чистая — как измеренная (D-75).
    r.summary.median_net_ms = median_ms;
    r.summary.avg_net_ms = median_ms;
    return r;
}

TEST(Settings, SensitivityStepsInHundredthsWithinBounds) {
    // Чувствительность 3D (D-58): шаг 0,05, сотые без накопленной ошибки.
    Settings s;
    s.sensitivity = 1.0;
    for (int i = 0; i < 20; ++i)
        step_setting(s, SettingRow::Sensitivity, 1);
    EXPECT_EQ(s.sensitivity, 2.0) << "двадцать шагов — ровно 2,00";
    step_setting(s, SettingRow::Sensitivity, -1);
    EXPECT_EQ(s.sensitivity, 1.95);
    step_setting(s, SettingRow::Sensitivity, -1000);
    EXPECT_EQ(s.sensitivity, kMinSensitivity);
    step_setting(s, SettingRow::Sensitivity, 1000);
    EXPECT_EQ(s.sensitivity, kMaxSensitivity);
}

TEST(Settings, AverageRunsStepsThroughList) {
    Settings s;
    EXPECT_EQ(s.average_runs, 50);
    step_setting(s, SettingRow::AverageRuns, 1);
    EXPECT_EQ(s.average_runs, 100);
    step_setting(s, SettingRow::AverageRuns, -3);
    EXPECT_EQ(s.average_runs, 20);
    step_setting(s, SettingRow::AverageRuns, -10);
    EXPECT_EQ(s.average_runs, 5);
    s.average_runs = 47;  // не ступень — от ближайшей
    step_setting(s, SettingRow::AverageRuns, 1);
    EXPECT_EQ(s.average_runs, 100);
}

TEST(Settings, ResetKeepsThemeAndEffects) {
    Settings s;
    s.average_runs = 200;
    s.sound = false;
    s.menu_effects = false;
    s.theme = "neon";
    s.hud = false;
    s.replays = false;
    s.font = 1;
    reset_settings(s);
    EXPECT_EQ(s.average_runs, 50);
    EXPECT_TRUE(s.sound);
    EXPECT_TRUE(s.hud) << "интерфейс замера — снова включён (D-45)";
    EXPECT_TRUE(s.replays);
    EXPECT_FALSE(s.menu_effects);
    EXPECT_EQ(s.theme, "neon");
    EXPECT_EQ(s.font, 1) << "шрифт сброс не трогает, как тему";
}

TEST(Settings, OutOfRangeFromFileGoesToDefault) {
    Settings s;
    s.average_runs = 0;
    s.theme.clear();
    EXPECT_EQ(reset_out_of_range(s), 2);
    EXPECT_EQ(s.average_runs, 50);
    EXPECT_EQ(s.theme, "dark");
    EXPECT_EQ(reset_out_of_range(s), 0);
}

TEST(Profile, NewProfileHasPresetsPinnedAndClassicSelected) {
    // Новый профиль (D-109): своих нет, предустановленные — все, закреплены
    // «Реакция на цвет», «Классика», «Выглядывание»; выбрана «Классика».
    const Profile p;
    EXPECT_TRUE(p.scenarios.empty());
    EXPECT_EQ(p.presets, preset_scenarios());
    EXPECT_EQ(p.pinned, (std::vector<int>{preset_id(0), preset_id(1), preset_id(5)}));
    const std::vector<Scenario> pinned = pinned_scenarios(p);
    ASSERT_EQ(pinned.size(), 3U);
    EXPECT_EQ(pinned[2].name, "Выглядывание");
    EXPECT_EQ(selected_options(p), normalized(preset_options(1, {}))) << "«Классика»";
}

TEST(Profile, PinnedOptionsAreScenarioOptionsNormalized) {
    Profile p;
    p.pinned = {preset_id(4)};  // «Флик»
    p.selected = 0;
    const MeasureOptions o = selected_options(p);
    EXPECT_EQ(o, normalized(preset_options(4, {})));
    EXPECT_FALSE(o.grows);
    // Закреплённых нет и номер вне их — «Классика» по умолчанию.
    p.pinned.clear();
    EXPECT_EQ(selected_options(p), normalized(preset_options(1, {})));
    p.pinned = {preset_id(4)};
    EXPECT_EQ(pinned_options(p, 99), normalized(preset_options(1, {})));
    EXPECT_EQ(pinned_options(p, -1), normalized(preset_options(1, {})));
    // Номер без сценария — пропущен.
    p.pinned = {42, preset_id(4)};
    EXPECT_EQ(pinned_scenarios(p).size(), 1U);
}

TEST(Profile, FindsOwnAndPresetScenarios) {
    Profile p;
    p.scenarios.push_back(own("Свой"));
    number_scenarios(p.scenarios);
    ASSERT_NE(find_scenario(p, 1), nullptr);
    EXPECT_EQ(find_scenario(p, 1)->name, "Свой");
    ASSERT_NE(find_scenario(p, preset_id(1)), nullptr);
    EXPECT_EQ(find_scenario(p, preset_id(1))->builtin, 1);
    EXPECT_EQ(find_scenario(p, 2), nullptr);
    EXPECT_EQ(find_scenario(p, preset_id(kCatalogSize)), nullptr);
    EXPECT_EQ(find_scenario(p, 0), nullptr);
    // Все — предустановленные, затем свои.
    const std::vector<const Scenario*> all = every_scenario(p);
    ASSERT_EQ(all.size(), static_cast<std::size_t>(kCatalogSize) + 1);
    EXPECT_EQ(all.front()->id, preset_id(0));
    EXPECT_EQ(all.back()->id, 1);
}

TEST(Profile, PinUnpinAndMoveKeepSelected) {
    Profile p;
    p.selected = 1;  // «Классика»
    pin(p, preset_id(3));
    EXPECT_EQ(p.pinned.back(), preset_id(3));
    EXPECT_EQ(p.selected, 1) << "выбранный — тот же";
    pin(p, preset_id(3));
    pin(p, 77);
    EXPECT_EQ(p.pinned.size(), 4U) << "уже закреплён и нет такого — ничего";
    move_pinned(p, preset_id(3), -3);
    EXPECT_EQ(p.pinned.front(), preset_id(3));
    EXPECT_EQ(p.selected, 2) << "«Классика» сдвинулась вниз";
    move_pinned(p, preset_id(3), 99);
    EXPECT_EQ(p.pinned.back(), preset_id(3)) << "сдвиг — в границах";
    EXPECT_EQ(p.selected, 1);
    unpin(p, preset_id(0));
    EXPECT_EQ(p.selected, 0) << "«Классика» — первая";
    EXPECT_FALSE(is_pinned(p, preset_id(0)));
    // Открепили выбранный — выбран следующий на его месте.
    unpin(p, preset_id(1));
    EXPECT_EQ(p.pinned.at(static_cast<std::size_t>(p.selected)), preset_id(5));
    unpin(p, preset_id(5));
    unpin(p, preset_id(3));
    EXPECT_TRUE(p.pinned.empty());
    EXPECT_EQ(p.selected, 0);
    pin(p, preset_id(2));
    EXPECT_EQ(p.selected, 0) << "первый закреплённый — выбран";
}

TEST(Profile, CopyPresetIsOwnAndPresetStaysTheSame) {
    Profile p;
    const Scenario before = *find_scenario(p, preset_id(1));
    const int id = copy_preset(p, 1);
    ASSERT_GT(id, 0);
    const Scenario* copy = find_scenario(p, id);
    ASSERT_NE(copy, nullptr);
    EXPECT_EQ(copy->stages, before.stages);
    EXPECT_EQ(copy->about, before.about);
    EXPECT_EQ(copy->builtin, std::nullopt) << "свой";
    EXPECT_EQ(copy->name, "Классика 2") << "имя без повтора";
    EXPECT_EQ(*find_scenario(p, preset_id(1)), before) << "предустановленный не меняется";
    EXPECT_EQ(copy_preset(p, 1), id + 1);
    EXPECT_EQ(p.scenarios.back().name, "Классика 3");
    // Программа каталога — тоже.
    ASSERT_GT(copy_preset(p, kPresetCount), 0);
    EXPECT_EQ(p.scenarios.back().stages, catalog_scenario(kPresetCount).stages);
    EXPECT_EQ(copy_preset(p, kCatalogSize), 0);
    EXPECT_EQ(copy_preset(p, -1), 0);
    // Своих — полный список: копии нет.
    while (static_cast<int>(p.scenarios.size()) < kMaxScenarios)
        p.scenarios.push_back(p.scenarios.front());
    EXPECT_EQ(copy_preset(p, 1), 0);
}

TEST(Profile, FreeNameSkipsOwnAndPresets) {
    Profile p;
    EXPECT_EQ(free_name(p, "Классика"), "Классика 2");
    EXPECT_EQ(free_name(p, "Мой"), "Мой");
    p.scenarios.push_back(own("Мой"));
    number_scenarios(p.scenarios);
    EXPECT_EQ(free_name(p, "Мой"), "Мой 2");
    EXPECT_EQ(free_name(p, "Мой", 1), "Мой") << "имя самого сценария — не в счёт";
}

TEST(Profile, DeletedOwnIsUnpinned) {
    Profile p;
    p.scenarios.push_back(own("А"));
    p.scenarios.push_back(own("Б"));
    number_scenarios(p.scenarios);
    pin(p, 1);
    pin(p, 2);
    p.selected = 3;  // «А»
    delete_own(p, 1);
    EXPECT_FALSE(is_pinned(p, 1));
    EXPECT_EQ(find_scenario(p, 1), nullptr);
    EXPECT_EQ(p.pinned.at(static_cast<std::size_t>(p.selected)), 2) << "следующий";
    delete_own(p, preset_id(0));
    EXPECT_NE(find_scenario(p, preset_id(0)), nullptr) << "предустановленный не удаляется";
}

TEST(Profile, RunTitleIsFirstScenarioPlayingTheSet) {
    Profile p;
    EXPECT_EQ(run_title(p, preset_options(1, {})), "Классика");
    MeasureOptions odd = preset_options(1, {});
    odd.target_size = 13;
    EXPECT_EQ(run_title(p, odd), kCustomScenarioName);
    p.scenarios.push_back(own("Мелкие", {stage_of(odd)}));
    EXPECT_EQ(run_title(p, odd), "Мелкие");
}

TEST(FinishGame, AppendsRunAndFindsNewBestPerCombo) {
    Profile p;
    const MeasureOptions classic = preset_options(1, {});
    const MeasureOptions flick = preset_options(4, {});
    EXPECT_TRUE(finish_game(p, run_of(classic, 100)).new_best);
    EXPECT_FALSE(finish_game(p, run_of(classic, 90)).new_best);
    EXPECT_FALSE(finish_game(p, run_of(classic, 100)).new_best) << "равный — не новый";
    EXPECT_TRUE(finish_game(p, run_of(flick, 10)).new_best) << "у другого набора — свой рекорд";
    EXPECT_TRUE(finish_game(p, run_of(classic, 101)).new_best);
    EXPECT_EQ(p.runs.size(), 5U);
}

TEST(FinishGame, ReactionRecordNeedsTwentyShotsByD13) {
    Profile p;
    const MeasureOptions screen = preset_options(0, {});
    EXPECT_FALSE(finish_game(p, run_of(screen, 0, 5, 5, 150)).new_best)
        << "5 реакций — в рекорд не идут";
    EXPECT_TRUE(finish_game(p, run_of(screen, 0, 20, 19, 300)).new_best);
    EXPECT_TRUE(finish_game(p, run_of(screen, 0, 25, 25, 250)).new_best) << "меньше — лучше";
    EXPECT_FALSE(finish_game(p, run_of(screen, 0, 25, 25, 260)).new_best);
}

TEST(FinishGame, AchievementsOnFinish) {
    Profile p;
    const MeasureOptions two = preset_options(2, {});
    const FinishResult first = finish_game(p, run_of(two, 600, 30, 28));
    // Первый замер, «Снайпер» (28 из 30 — 93 %), «Обе руки» (600 очков).
    EXPECT_EQ(first.unlocked, (std::vector<int>{0, 5, 7}));
    EXPECT_TRUE(finish_game(p, run_of(two, 700)).unlocked.empty());
}

TEST(Achievements, OnHitEvents) {
    Profile p;
    GameEvent hit{.kind = GameEventKind::Hit,
                  .position = {},
                  .accuracy = 0.5,
                  .reaction = ms(200),
                  .net = ms(200),
                  .combo = 1,
                  .score = 13};
    EXPECT_TRUE(achievements_on_event(p, hit).empty());
    hit.accuracy = 0.95;
    EXPECT_EQ(achievements_on_event(p, hit), (std::vector<int>{1}));
    // «Молниеносно» — по чистой реакции (D-75): измерено 160, чистая 149.
    hit.reaction = ms(160);
    hit.net = ms(149);
    EXPECT_EQ(achievements_on_event(p, hit), (std::vector<int>{2}));
    hit.combo = 100;
    hit.score = 1000;
    EXPECT_EQ(achievements_on_event(p, hit), (std::vector<int>{3, 4}));
    EXPECT_TRUE(achievements_on_event(p, hit).empty());

    // У 3D точность — голова (100 %) или тело: «В яблочко» за голову не
    // даётся, «Молниеносно» — как у всех.
    Profile peek;
    const GameEvent head{.kind = GameEventKind::Hit,
                         .position = {},
                         .accuracy = 1.0,
                         .reaction = ms(149),
                         .net = ms(149),
                         .combo = 1,
                         .score = 26};
    EXPECT_EQ(achievements_on_event(peek, head, Stimulus::Peek), (std::vector<int>{2}));

    Profile q;
    const GameEvent tracked{.kind = GameEventKind::Tracked, .position = {}, .score = 5000};
    EXPECT_TRUE(achievements_on_event(q, tracked).empty()) << "только по попаданию щелчком";
    EXPECT_FALSE(unlock(q, 8));
    EXPECT_EQ(kAchievements[7].key, "two_hands");
}

}  // namespace
}  // namespace aim::core
