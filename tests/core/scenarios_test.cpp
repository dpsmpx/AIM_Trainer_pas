// Сценарии меню (D-65): встроенные, «Вернуть встроенные», имена для игрока
// и замеров, поле имени.

#include "core/scenarios.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/lang.h"

namespace aim::core {
namespace {

TEST(Scenarios, BuiltinsArePresetsInOrderWithSettings) {
    const std::vector<Scenario> list = builtin_scenarios({.lives = 7, .ending = Ending::Time});
    ASSERT_EQ(static_cast<int>(list.size()), kPresetCount);
    for (int i = 0; i < kPresetCount; ++i) {
        const Scenario& s = list.at(static_cast<std::size_t>(i));
        EXPECT_EQ(s.builtin, i);
        EXPECT_EQ(s.name, kPresets.at(static_cast<std::size_t>(i)).name);
        EXPECT_EQ(main_options(s), preset_options(i, {.lives = 7, .ending = Ending::Time}));
    }
}

TEST(Scenarios, MissingBuiltinsCountsOnlyPresets) {
    std::vector<Scenario> list = builtin_scenarios();
    list.erase(list.begin() + 2);
    list.erase(list.begin());
    list.push_back({.name = "Мой", .builtin = {}, .adapt = {}, .about = {}});
    EXPECT_EQ(missing_builtins(list), 2);
    list.push_back(builtin_scenario(0));
    EXPECT_EQ(missing_builtins(list), 1);
}

TEST(Scenarios, TitleTranslatesDefaultNamesOnly) {
    const Scenario classic = builtin_scenario(1);
    const Scenario custom{
        .name = std::string(kCustomScenarioName), .builtin = {}, .adapt = {}, .about = {}};
    const Scenario own{.name = "Моя разминка", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(scenario_title(classic), "Классика");
    set_lang(Lang::En);
    EXPECT_EQ(scenario_title(classic), "Classic");
    EXPECT_EQ(scenario_title(custom), "Custom scenario");
    EXPECT_EQ(scenario_title(own), "Моя разминка") << "имя игрока — как ввёл";
    set_lang(Lang::Ru);
}

TEST(Scenarios, DescriptionOfEditedBuiltinShowsOptions) {
    Scenario s = builtin_scenario(1);
    EXPECT_EQ(scenario_description(s), kPresets[1].description);
    main_options(s).target_size = 30;
    EXPECT_EQ(scenario_description(s), kPresets[1].description) << "тот же вид — описание набора";
    main_options(s).moving = true;
    EXPECT_TRUE(scenario_description(s).starts_with("Свои опции: "));
}

TEST(Scenarios, RunTitleByParametersElseCustom) {
    std::vector<Scenario> list = builtin_scenarios();
    list[1].name = "Разминка";
    EXPECT_EQ(run_title(list, preset_options(1, {})), "Разминка") << "имя — по параметрам";
    EXPECT_EQ(run_title(list, preset_options(4, {})), "Флик");
    MeasureOptions other = preset_options(1, {});
    other.target_size = 22;
    EXPECT_EQ(run_title(list, other), "Свой сценарий");
    list.push_back(
        {.name = "Мелкие", .stages = {stage_of(other)}, .builtin = {}, .adapt = {}, .about = {}});
    EXPECT_EQ(run_title(list, other), "Мелкие");
    // Параметры — как у ключа: опции, к замеру не относящиеся, не в счёт.
    MeasureOptions same = other;
    same.duration_s = 120;  // окончание по жизням — время не в счёт
    EXPECT_EQ(run_title(list, same), "Мелкие");
}

TEST(Scenarios, NamesAreCleanedAndUnique) {
    EXPECT_EQ(clean_name("  Мой\tзамер \r\n"), "Мойзамер");
    EXPECT_EQ(clean_name("   "), "");
    EXPECT_EQ(utf8_length(clean_name(std::string(60, 'z'))), kMaxScenarioName);
    EXPECT_EQ(utf8_length("ёжик"), 4);
    EXPECT_EQ(drop_last_char("ёжик"), "ёжи");
    EXPECT_EQ(drop_last_char("ё"), "");
    EXPECT_EQ(drop_last_char(""), "");
    EXPECT_EQ(append_name("ёж", " и\x7fк"), "ёж ик");
    const std::string full(kMaxScenarioName, 'a');
    EXPECT_EQ(append_name(full, "ё"), full) << "длиннее — не дописывается";

    std::vector<Scenario> list = builtin_scenarios();
    EXPECT_EQ(unique_name(list, "Новый"), "Новый");
    EXPECT_EQ(unique_name(list, "Классика"), "Классика 2");
    list.push_back({.name = "Классика 2", .builtin = {}, .adapt = {}, .about = {}});
    EXPECT_EQ(unique_name(list, "Классика"), "Классика 3");
    EXPECT_EQ(unique_name(list, "Классика 2", static_cast<int>(list.size()) - 1), "Классика 2")
        << "своё имя — не повтор";
    // Имя встроенного на языке интерфейса — тоже занято.
    set_lang(Lang::En);
    EXPECT_EQ(unique_name(list, "Flick"), "Flick 2");
    set_lang(Lang::Ru);
}

TEST(Stages, ConditionAndAccuracyByVariants) {
    Stage s;
    EXPECT_FALSE(has_condition(s));
    s.pass_reaction_ms = 300;
    EXPECT_TRUE(has_condition(s));
    s.pass_reaction_ms = 0;
    s.pass_accuracy = 80;
    EXPECT_TRUE(has_condition(s));
    // У наведения условия точности нет; у смены цвета наведения нет вовсе.
    s.variants.front().action = Action::Hover;
    EXPECT_FALSE(accuracy_applies(s.variants.front()));
    EXPECT_FALSE(has_condition(s));
    MeasureOptions screen;
    screen.stimulus = Stimulus::Screen;
    screen.action = Action::Hover;  // скрытое прежнее значение
    EXPECT_TRUE(accuracy_applies(screen));
    s.variants.push_back(screen);
    EXPECT_TRUE(has_condition(s));
}

TEST(Stages, NormalizedDropsWhatDoesNotApply) {
    Stage s;
    s.variants.front().action = Action::Hover;
    s.variants.front().bombs = true;
    s.pass_accuracy = 80;
    s.attempts = 7;
    const Stage n = normalized_stage(s);
    EXPECT_EQ(n.variants.front(), normalized(s.variants.front()));
    EXPECT_EQ(n.pass_accuracy, 0) << "точность — не к наведению";
    EXPECT_EQ(n.attempts, kDefaultAttempts) << "без условия попытки не в счёт";
    s.pass_reaction_ms = 250;
    EXPECT_EQ(normalized_stage(s).attempts, 7);
    // Удержание (D-106) — только у стрейфа, реакция — у всех, кроме него.
    s.pass_hold = 70;
    EXPECT_EQ(normalized_stage(s).pass_hold, 0);
    Stage strafe = stage_of(preset_options(13, {}));
    strafe.pass_reaction_ms = 250;
    strafe.pass_hold = 70;
    const Stage ns = normalized_stage(strafe);
    EXPECT_EQ(ns.pass_reaction_ms, 0) << "реакций у стрейфа нет";
    EXPECT_EQ(ns.pass_hold, 70);
}

TEST(Stages, ResetOutOfRange) {
    Stage ok;
    ok.pass_accuracy = 100;
    ok.pass_reaction_ms = kMaxPassReactionMs;
    ok.pass_hold = kMaxPassHold;
    ok.attempts = kMaxAttempts;
    Stage copy = ok;
    EXPECT_EQ(reset_out_of_range(copy), 0);
    EXPECT_EQ(copy, ok);

    Stage bad;
    bad.variants.clear();
    bad.pass_accuracy = 101;
    bad.pass_reaction_ms = 95;
    bad.pass_hold = 72;  // не кратно шагу
    bad.attempts = 0;
    EXPECT_EQ(reset_out_of_range(bad), 5);
    EXPECT_EQ(bad, Stage{});

    Stage many;
    many.variants.resize(kMaxVariants + 2);
    many.variants.front().lives = 0;
    many.pass_reaction_ms = 255;  // не кратно шагу
    EXPECT_EQ(reset_out_of_range(many), 3);
    EXPECT_EQ(static_cast<int>(many.variants.size()), kMaxVariants);
    EXPECT_EQ(many.variants.front().lives, MeasureOptions{}.lives);
    EXPECT_EQ(many.pass_reaction_ms, 0);
}

TEST(Stages, CompositeSetsAndTitles) {
    Scenario s = builtin_scenario(1);
    EXPECT_FALSE(composite(s.stages)) << "встроенный — один этап, один вариант";
    EXPECT_EQ(scenario_sets(s), std::vector<MeasureOptions>{main_options(s)});
    s.stages.front().pass_reaction_ms = 400;
    EXPECT_TRUE(composite(s.stages)) << "условие — уже составной";
    s.stages.front().pass_reaction_ms = 0;

    // Второй этап: «Реакция на цвет» или та же «Классика» — набор не повторяется.
    Stage second = stage_of(preset_options(0, {}));
    second.variants.push_back(main_options(s));
    s.stages.push_back(second);
    EXPECT_TRUE(composite(s.stages));
    const std::vector<MeasureOptions> sets = scenario_sets(s);
    ASSERT_EQ(sets.size(), 2U);
    EXPECT_EQ(sets[0], main_options(s));
    EXPECT_EQ(sets[1], preset_options(0, {}));
    EXPECT_TRUE(plays_set(s, preset_options(0, {})));
    EXPECT_FALSE(plays_set(s, preset_options(2, {})));
    EXPECT_EQ(scenario_description(s), "Этапов: 2. Классика → Реакция на цвет / Классика.");

    // Имя замера — сценарий, который играет набор любым вариантом.
    std::vector<Scenario> list{builtin_scenario(2), s};
    list[1].name = "Разминка";
    list[1].builtin.reset();
    EXPECT_EQ(run_title(list, preset_options(0, {})), "Разминка");
    EXPECT_EQ(run_title(list, preset_options(3, {})), "Свой сценарий");

    // «Усложнять» (D-100): набор страницы — на ступени игрока; играет и
    // узнаётся набор любой ступени.
    Scenario adaptive = builtin_scenario(1);
    adaptive.stages.front().adapt =
        default_adaptation(AdaptOption::Lifetime, main_options(adaptive));
    const Adaptation& rule = adaptive.stages.front().adapt;
    set_adapt_state(adaptive, 0, {.step = 3, .streak = 0, .best = 3, .rule = adapt_rule_key(rule)});
    const MeasureOptions third = at_step(main_options(adaptive), rule, 3);
    EXPECT_EQ(scenario_sets(adaptive), std::vector<MeasureOptions>{third});
    EXPECT_EQ(played_sets(adaptive).size(), static_cast<std::size_t>(rule.steps));
    for (int step = 1; step <= rule.steps; ++step)
        EXPECT_TRUE(plays_set(adaptive, at_step(main_options(adaptive), rule, step))) << step;
    EXPECT_EQ(set_place(adaptive, third).value_or(SetPlace{.stage = 9, .variant = 9}).stage, 0);
    adaptive.name = "Лесенка";
    adaptive.builtin.reset();
    EXPECT_EQ(run_title({adaptive}, at_step(main_options(adaptive), rule, rule.steps)), "Лесенка");

    // Главный набор — и для правки, пустой сценарий получает этап.
    Scenario empty{.name = "x", .stages = {}, .builtin = {}, .adapt = {}, .about = {}};
    main_options(empty).lives = 4;
    ASSERT_EQ(empty.stages.size(), 1U);
    EXPECT_EQ(empty.stages.front().variants.front().lives, 4);
}

TEST(Stages, StepConditionRows) {
    Stage s;
    step_stage(s, StageRow::Accuracy, -1);
    EXPECT_EQ(s.pass_accuracy, 0);
    step_stage(s, StageRow::Accuracy, 3);
    EXPECT_EQ(s.pass_accuracy, 3 * kPassAccuracyStep);
    step_stage(s, StageRow::Accuracy, 100);
    EXPECT_EQ(s.pass_accuracy, kMaxPassAccuracy);
    step_stage(s, StageRow::Reaction, -1);
    EXPECT_EQ(s.pass_reaction_ms, 0) << "с нуля «−» — ничего";
    step_stage(s, StageRow::Reaction, 1);
    EXPECT_EQ(s.pass_reaction_ms, kDefaultPassReactionMs);
    step_stage(s, StageRow::Reaction, 1);
    EXPECT_EQ(s.pass_reaction_ms, kDefaultPassReactionMs + kPassReactionStepMs);
    s.pass_reaction_ms = kMinPassReactionMs;
    step_stage(s, StageRow::Reaction, -1);
    EXPECT_EQ(s.pass_reaction_ms, 0) << "ниже меньшей — без условия";
    s.pass_reaction_ms = kMaxPassReactionMs;
    step_stage(s, StageRow::Reaction, 1);
    EXPECT_EQ(s.pass_reaction_ms, kMaxPassReactionMs);
    step_stage(s, StageRow::Hold, 14);
    EXPECT_EQ(s.pass_hold, 14 * kPassHoldStep);
    step_stage(s, StageRow::Hold, 100);
    EXPECT_EQ(s.pass_hold, kMaxPassHold);
    EXPECT_EQ(stage_value(s, s.variants.front(), StageRow::Hold), "100 %");
    step_stage(s, StageRow::Hold, -100);
    EXPECT_EQ(s.pass_hold, 0);
    EXPECT_EQ(stage_value(s, s.variants.front(), StageRow::Hold), "нет");
    EXPECT_EQ(stage_label(StageRow::Hold), "Удержание не ниже");
    step_stage(s, StageRow::Attempts, -10);
    EXPECT_EQ(s.attempts, kMinAttempts);
    step_stage(s, StageRow::Attempts, 100);
    EXPECT_EQ(s.attempts, kMaxAttempts);
    Stage copy = s;
    step_stage(copy, StageRow::Move, 1);
    EXPECT_EQ(copy, s);
    Stage checked = s;
    EXPECT_EQ(reset_out_of_range(checked), 0) << "шаги — в границах файла";
}

TEST(ScenarioAbout, DifficultyWordsAndCycle) {
    for (int i = 0; i < kDifficulties; ++i) {
        const auto d = static_cast<Difficulty>(i);
        EXPECT_EQ(parse_difficulty(difficulty_word(d)), d);
        EXPECT_FALSE(difficulty_name(d).empty());
    }
    EXPECT_EQ(parse_difficulty("legendary"), std::nullopt);
    EXPECT_EQ(next_difficulty(Difficulty::None), Difficulty::Easy);
    EXPECT_EQ(next_difficulty(Difficulty::Expert), Difficulty::None);
    // Встроенные — со своей сложностью (D-102).
    EXPECT_EQ(builtin_scenario(0).about.difficulty, Difficulty::Easy);
    EXPECT_EQ(builtin_scenario(4).about.difficulty, Difficulty::Hard);
    EXPECT_EQ(builtin_scenario(10).about.difficulty, Difficulty::Expert);
    for (int i = 0; i < kPresetCount; ++i)
        EXPECT_NE(builtin_difficulty(i), Difficulty::None) << i;
    EXPECT_EQ(builtin_difficulty(kPresetCount), Difficulty::None);
}

TEST(ScenarioAbout, TagsFromInput) {
    EXPECT_EQ(parse_tags(" разминка ,CS2,, cs2 ,AWP"),
              (std::vector<std::string>{"разминка", "CS2", "AWP"}));
    EXPECT_EQ(parse_tags(""), std::vector<std::string>{});
    EXPECT_EQ(parse_tags("a,b,c,d,e,f").size(), static_cast<std::size_t>(kMaxTags));
    EXPECT_EQ(parse_tags(std::string(30, 'x')).front().size(),
              static_cast<std::size_t>(kMaxTagChars));
    EXPECT_EQ(tags_text({"разминка", "CS2"}), "разминка, CS2");
    EXPECT_EQ(parse_tags(tags_text({"a b", "c"})), (std::vector<std::string>{"a b", "c"}));
    // Метка в kMaxTagChars знаков — та же после записи через «, » (нашла
    // проверка на мусоре ParseFuzz.Scenario).
    const std::string longest(static_cast<std::size_t>(kMaxTagChars), '9');
    EXPECT_EQ(parse_tags(tags_text({"a", longest})), (std::vector<std::string>{"a", longest}));
    EXPECT_EQ(clean_text("   abcd  ", 3), "abc") << "пробелы слева — не в счёт";
    EXPECT_EQ(clean_text("ab   cd", 3), "ab");
    ScenarioAbout about{.description = "  текст\t ",
                        .difficulty = Difficulty::Hard,
                        .tags = {"a", "a", " "},
                        .version = 0,
                        .author = "кто"};
    EXPECT_EQ(reset_out_of_range(about), 3);
    EXPECT_EQ(about.description, "текст");
    EXPECT_EQ(about.tags, std::vector<std::string>{"a"});
    EXPECT_EQ(about.version, 1);
    EXPECT_EQ(reset_out_of_range(about), 0);
}

TEST(ScenarioAbout, ListFiltersCycleDifficultiesThenTags) {
    // Фильтр списка (D-102): «Все», сложности, что есть, по порядку, затем
    // метки по первой встрече без учёта регистра латиницы.
    std::vector<Scenario> list = builtin_scenarios();
    list.at(1).about.difficulty = Difficulty::Medium;
    list.at(0).about.tags = {"CS2", "разминка"};
    list.at(4).about.tags = {"cs2", "флик"};
    std::vector<Scenario> easy_hard;
    for (const Scenario& s : list)
        if (s.about.difficulty != Difficulty::Expert && s.about.difficulty != Difficulty::Medium)
            easy_hard.push_back(s);
    const std::vector<ListFilter> filters = list_filters(easy_hard);
    ASSERT_EQ(filters.size(), 6U);
    EXPECT_EQ(filters[0], ListFilter{});
    EXPECT_EQ(filters[1].difficulty, Difficulty::Easy);
    EXPECT_EQ(filters[2].difficulty, Difficulty::Hard);
    EXPECT_EQ(filters[3].tag, "CS2");
    EXPECT_EQ(filters[4].tag, "разминка");
    EXPECT_EQ(filters[5].tag, "флик");
    const ListFilter cs2{.kind = ListFilter::Kind::Tag, .difficulty = {}, .tag = "cs2"};
    EXPECT_TRUE(fits_filter(list.at(0), cs2));
    EXPECT_TRUE(fits_filter(list.at(4), cs2));
    EXPECT_FALSE(fits_filter(list.at(2), cs2));
    EXPECT_TRUE(fits_filter(list.at(2), ListFilter{}));
    const ListFilter medium{
        .kind = ListFilter::Kind::Difficulty, .difficulty = Difficulty::Medium, .tag = {}};
    EXPECT_TRUE(fits_filter(list.at(1), medium));
    EXPECT_FALSE(fits_filter(list.at(0), medium));
    // По кругу: после последней метки — «Все»; фильтра, которого в списке
    // нет, — «Все», а следующий — первый после «Все».
    EXPECT_EQ(live_filter(easy_hard, cs2).tag, "CS2");
    EXPECT_EQ(next_filter(easy_hard, filters[2]), filters[3]);
    EXPECT_EQ(next_filter(easy_hard, filters[5]), ListFilter{});
    EXPECT_EQ(live_filter(easy_hard, medium), ListFilter{});
    EXPECT_EQ(next_filter(easy_hard, medium), filters[1]);
    EXPECT_EQ(list_filters({}), std::vector<ListFilter>{ListFilter{}});
    EXPECT_EQ(next_filter({}, ListFilter{}), ListFilter{});
}

}  // namespace
}  // namespace aim::core
