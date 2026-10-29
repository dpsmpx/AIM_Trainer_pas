// Файл своего сценария scenario.dpaim (D-97, D-111): сценарий из кода его
// файла, прежний формат и чужой файл, экспорт и «Загрузить», ключ
// сценария. Сам код — tests/core/scenario_code_test.cpp.

#include "core/scenario_file.h"

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/catalog.h"

namespace aim::core {
namespace {

std::vector<Stage> sample() {
    Stage first;
    first.variants.front().stimulus = Stimulus::Screen;
    first.variants.front().catch_trials = true;
    first.pass_reaction_ms = 300;
    first.attempts = 5;
    Stage second;
    second.variants.front().target_size = 30;
    MeasureOptions hover;
    hover.action = Action::Hover;
    hover.moving = true;
    second.variants.push_back(hover);
    second.pass_accuracy = 80;
    return {first, second};
}

TEST(ScenarioFile, KeyCountsAdaptationAndHold) {
    // Правило «Усложнять» (D-100) — часть ключа; без правила ключ прежний.
    std::vector<Stage> stages = sample();
    stages[1].adapt = {.option = AdaptOption::Size, .easy = 40, .hard = 20, .steps = 5};
    std::vector<Stage> plain = stages;
    plain[1].adapt = {};
    EXPECT_NE(scenario_key(stages), scenario_key(plain));
    std::vector<Stage> other = stages;
    other[1].adapt.steps = 4;
    EXPECT_NE(scenario_key(stages), scenario_key(other));
    // Условие удержания (D-106): только заданное — в ключе; ключ прежних
    // сценариев — тот же, что до него.
    EXPECT_EQ(scenario_key(sample()), "de09370212ad570d") << "ключ до D-106";
    std::vector<Stage> strafe{stage_of(preset_options(13, {}))};
    const std::string plain_key = scenario_key(strafe);
    strafe[0].pass_hold = 70;
    EXPECT_NE(scenario_key(strafe), plain_key);
    // Не к стрейфу удержание — не в ключе.
    std::vector<Stage> classic = sample();
    classic[1].pass_hold = 70;
    EXPECT_EQ(scenario_key(classic), scenario_key(sample()));
}

TEST(ScenarioFile, KeyFollowsEssenceNotName) {
    const std::vector<Stage> stages = sample();
    const std::string key = scenario_key(stages);
    EXPECT_EQ(key.size(), 16U);
    EXPECT_EQ(key.find_first_not_of("0123456789abcdef"), std::string::npos);

    std::vector<Stage> same = stages;
    std::swap(same[1].variants[0], same[1].variants[1]);  // порядок вариантов — не в счёт
    same[0].variants[0].target_size = 50;  // у смены цвета размера нет
    EXPECT_EQ(scenario_key(same), key);

    std::vector<Stage> other = stages;
    other[0].pass_reaction_ms = 310;
    EXPECT_NE(scenario_key(other), key);
    other = stages;
    std::swap(other[0], other[1]);  // порядок этапов — в счёт
    EXPECT_NE(scenario_key(other), key);
    other = stages;
    other[0].attempts = 2;
    EXPECT_NE(scenario_key(other), key);

    // Без условия попытки — не в счёт.
    std::vector<Stage> a(1);
    std::vector<Stage> b(1);
    b[0].attempts = 7;
    EXPECT_EQ(scenario_key(a), scenario_key(b));
}

TEST(ScenarioFile, SettleOwnFromFile) {
    std::vector<std::string> reset;
    // Файл прочитан — имя, этапы и всё о нём из него; без имени — пусто:
    // его даст список без повтора.
    Scenario s{.name = "Прежнее", .builtin = {}, .adapt = {}, .about = {}};
    const std::string text = write_scenario_code("", sample());
    EXPECT_EQ(settle_scenario(s, text, reset), ScenarioSource::File);
    EXPECT_TRUE(s.name.empty());
    EXPECT_EQ(s.stages, sample());
    EXPECT_EQ(reset, std::vector<std::string>{"name"});
    // С диска — мягко (D-111): не то значение — по умолчанию и в reset;
    // метка BOM (Блокнот) — тот же файл.
    std::string spoiled = write_scenario_code("Моя", sample());
    spoiled.replace(spoiled.find("\"size\": 30"), 10, "\"size\": 500");
    Scenario fixed{.name = "", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(fixed, "\xEF\xBB\xBF" + spoiled, reset), ScenarioSource::File);
    EXPECT_EQ(fixed.name, "Моя");
    EXPECT_EQ(fixed.stages[1].variants[0].target_size, MeasureOptions{}.target_size);
    EXPECT_EQ(reset, std::vector<std::string>{"stage.2.variant.1.size"});

    // Файла нет — убрать: предустановленные файлов не имеют (D-109).
    Scenario own{.name = "Моя", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(own, std::nullopt, reset), ScenarioSource::Missing);

    // Не код этой версии (D-108): «Классика» без имени.
    Scenario nameless{.name = "Моя", .builtin = {}, .adapt = {}, .about = {}};
    nameless.about.author = "кто-то";
    EXPECT_EQ(settle_scenario(nameless, "мусор", reset), ScenarioSource::Broken);
    EXPECT_EQ(nameless.stages, builtin_scenario(1).stages);
    EXPECT_TRUE(nameless.name.empty());
    EXPECT_EQ(nameless.about, ScenarioAbout{});
    Scenario empty{.name = "", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(empty, "", reset), ScenarioSource::Broken);
    std::string newer = text;
    newer.replace(newer.find("\"dpaim\": 1"), 10, "\"dpaim\": 2");
    Scenario other{.name = "Моя", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(other, newer, reset), ScenarioSource::Broken) << "другая версия";
    const std::string ini =
        "# DP AIM Trainer scenario v2\n[scenario]\nname=Моя\n\n[stage.1]\n\n"
        "[stage.1.variant.1]\nstimulus=screen\n";
    Scenario was{.name = "Моя", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(was, ini, reset), ScenarioSource::Broken)
        << "прежний scenario.ini — не читается";

    // Копия программы каталога — свой: изменённые этапы и описание — из
    // файла.
    Scenario copy = catalog_scenario(kPresetCount);
    copy.builtin.reset();
    copy.about.description = "моё";
    copy.stages.pop_back();
    Scenario read{.name = "", .builtin = {}, .adapt = {}, .about = {}};
    ASSERT_EQ(settle_scenario(read, write_scenario_code(copy.name, copy.stages, copy.about), reset),
              ScenarioSource::File);
    EXPECT_EQ(read.stages, copy.stages);
    EXPECT_EQ(read.about.description, "моё");
    EXPECT_EQ(read.name, copy.name);
}

TEST(ScenarioFile, ExportNameAndImport) {
    const LocalTime when{.year = 2026, .month = 10, .day = 22, .hour = 23};
    EXPECT_EQ(scenario_export_name(12, when), "export_scenario_12_20261022.dpaim");
    EXPECT_TRUE(is_scenario_export("export_scenario_12_20261022.dpaim"));
    EXPECT_FALSE(is_scenario_export("export_scenario__20261022.dpaim"));
    EXPECT_FALSE(is_scenario_export("export_scenario_12_2026102.dpaim"));
    EXPECT_FALSE(is_scenario_export("export_scenario_x_20261022.dpaim"));
    EXPECT_FALSE(is_scenario_export("export_scenario_12_20261022.ini")) << "прежний — не наш";
    EXPECT_FALSE(is_scenario_export("export_scenario_12_20261022.txt"));
    // «Загрузить»: этапы — из кода, имя — без повтора, не встроенный, без
    // номера.
    const std::vector<Scenario> list = builtin_scenarios();
    ScenarioCode f =
        read_scenario_code(write_scenario_code("Классика", sample()), CodeMode::Lenient);
    const Scenario s = imported_scenario(f, list);
    EXPECT_EQ(s.name, "Классика 2");
    EXPECT_EQ(s.stages, sample());
    EXPECT_FALSE(s.builtin.has_value());
    EXPECT_EQ(s.id, 0);
    f.name.clear();
    EXPECT_EQ(imported_scenario(f, list).name, kCustomScenarioName);
}

TEST(ScenarioFile, ImportKeepsAbout) {
    // «Загрузить» — со всем о сценарии.
    ScenarioCode f;
    f.ok = true;
    f.stages = builtin_scenario(10).stages;
    f.about.author = "кто-то";
    EXPECT_EQ(imported_scenario(f, {}).about.author, "кто-то");
}

}  // namespace
}  // namespace aim::core
