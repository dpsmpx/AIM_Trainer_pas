// Файл сценария scenario.ini (D-97): запись и чтение этапов с вариантами,
// испорченные ключи и разделы, чужой и новый файл, ключ сценария.

#include "core/scenario_file.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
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

TEST(ScenarioFile, WritesSectionsInOrder) {
    const std::string text = write_scenario_file("Разминка", sample(), {}, "\r\n");
    EXPECT_TRUE(text.starts_with(std::string(kScenarioVersionLine) +
                                 "\r\n[scenario]\r\nname=Разминка\r\nversion=1\r\n"
                                 "difficulty=none\r\n\r\n[stage.1]\r\n"
                                 "pass_accuracy=0\r\npass_reaction_ms=300\r\nattempts=5\r\n"
                                 "\r\n[stage.1.variant.1]\r\nstimulus=screen\r\n"))
        << text;
    EXPECT_NE(text.find("\r\n[stage.2.variant.2]\r\nstimulus=target\r\naction=hover\r\n"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("\r\ncatch=1\r\n"), std::string::npos);
}

TEST(ScenarioFile, RoundTrip) {
    const std::vector<Stage> stages = sample();
    const ScenarioFile f = read_scenario_file(write_scenario_file("Разминка", stages));
    EXPECT_TRUE(f.ok);
    EXPECT_TRUE(f.reset.empty()) << f.reset.front();
    EXPECT_EQ(f.name, "Разминка");
    EXPECT_EQ(f.stages, stages);
}

TEST(ScenarioFile, AdaptationIsVersion2) {
    // Без правила «Усложнять» — версия 1, как прежде (D-100).
    std::vector<Stage> stages = sample();
    EXPECT_TRUE(write_scenario_file("Разминка", stages).starts_with(kScenarioVersionLine));
    stages[1].adapt = {.option = AdaptOption::Size, .easy = 40, .hard = 20, .steps = 5};
    MeasureOptions yard;
    yard.stimulus = Stimulus::Peek;
    yard.arena = Arena::Yard;
    stages[0].variants.front() = yard;
    stages[0].adapt = {.option = AdaptOption::Range,
                       .easy = static_cast<int>(Range::Near),
                       .hard = static_cast<int>(Range::Far),
                       .steps = 3};
    const std::string text = write_scenario_file("Разминка", stages);
    EXPECT_TRUE(text.starts_with(kScenarioVersionLine2)) << text;
    EXPECT_NE(text.find("attempts=3\nadapt=size\nadapt_easy=40\nadapt_hard=20\nadapt_steps=5\n"),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("adapt=range\nadapt_easy=near\nadapt_hard=far\n"), std::string::npos);
    const ScenarioFile f = read_scenario_file(text);
    EXPECT_TRUE(f.ok);
    EXPECT_TRUE(f.reset.empty()) << f.reset.front();
    EXPECT_EQ(f.stages, stages);
    // Правило — часть ключа сценария; без правила ключ прежний.
    std::vector<Stage> plain = stages;
    plain[0].adapt = {};
    plain[1].adapt = {};
    EXPECT_NE(scenario_key(stages), scenario_key(plain));
    std::vector<Stage> other = stages;
    other[1].adapt.steps = 4;
    EXPECT_NE(scenario_key(stages), scenario_key(other));
}

TEST(ScenarioFile, StrafeHoldIsWrittenOnlyWhenSetAndKeysStay) {
    // Условие удержания (D-106): только заданное — в файле и ключе; ключ
    // прежних сценариев — тот же, что до него.
    const std::vector<Stage> old = sample();
    EXPECT_EQ(write_scenario_file("Разминка", old).find("pass_hold"), std::string::npos);
    EXPECT_EQ(scenario_key(old), "de09370212ad570d") << "ключ до D-106";
    std::vector<Stage> stages{stage_of(preset_options(13, {}))};
    const std::string plain_key = scenario_key(stages);
    stages[0].pass_hold = 70;
    const std::string text = write_scenario_file("Стрейф", stages);
    EXPECT_NE(text.find("pass_reaction_ms=0\npass_hold=70\nattempts=3\n"), std::string::npos)
        << text;
    const ScenarioFile f = read_scenario_file(text);
    EXPECT_TRUE(f.ok);
    EXPECT_TRUE(f.reset.empty()) << f.reset.front();
    EXPECT_EQ(f.stages, stages);
    EXPECT_NE(scenario_key(stages), plain_key);
    // Не к стрейфу удержание — не в ключе.
    std::vector<Stage> classic = old;
    classic[1].pass_hold = 70;
    EXPECT_EQ(scenario_key(classic), scenario_key(old));
    // Вне границ — без условия, в reset.
    std::string broken = text;
    broken.replace(broken.find("pass_hold=70"), 12, "pass_hold=33");
    const ScenarioFile bad = read_scenario_file(broken);
    ASSERT_EQ(bad.stages.size(), 1U);
    EXPECT_EQ(bad.stages.front().pass_hold, 0);
    EXPECT_FALSE(bad.reset.empty());
}

TEST(ScenarioFile, BrokenAdaptationIsDropped) {
    const std::string head =
        std::string(kScenarioVersionLine2) + "\n[scenario]\nname=X\n[stage.1]\n";
    const std::string variant = "[stage.1.variant.1]\nstimulus=target\n";
    for (const char* rule : {"adapt=stimulus\nadapt_easy=target\nadapt_hard=peek\nadapt_steps=3\n",
                             "adapt=size\nadapt_easy=big\nadapt_hard=20\nadapt_steps=3\n",
                             "adapt=range\nadapt_easy=any\nadapt_hard=far\nadapt_steps=3\n",
                             "adapt=size\nadapt_easy=40\nadapt_hard=20\n"}) {
        std::string text = head;
        text += rule;
        text += variant;
        const ScenarioFile f = read_scenario_file(text);
        ASSERT_TRUE(f.ok) << rule;
        EXPECT_FALSE(f.stages.front().adapt.active()) << rule;
        EXPECT_EQ(f.reset, (std::vector<std::string>{"stage.1.adapt"})) << rule;
    }
    // Вне границ — к ним: ступеней не больше значений между краями.
    const ScenarioFile f = read_scenario_file(
        head + "adapt=dash\nadapt_easy=walk\nadapt_hard=knife\nadapt_steps=8\n" + variant);
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.stages.front().adapt.steps, 3);
    EXPECT_EQ(f.reset, (std::vector<std::string>{"stage.1"}));
}

TEST(ScenarioFile, NameIsCleanedAndMissingNameReported) {
    const std::string text = write_scenario_file("  Имя\tс\nпереводом  ", sample());
    EXPECT_EQ(read_scenario_file(text).name, "Имяспереводом") << "управляющие знаки — вон";
    std::string nameless = text;
    const std::size_t at = nameless.find("name=");
    nameless.erase(at, nameless.find('\n', at) - at + 1);
    const ScenarioFile f = read_scenario_file(nameless);
    EXPECT_TRUE(f.ok);
    EXPECT_TRUE(f.name.empty());
    EXPECT_EQ(f.reset, std::vector<std::string>{"name"});
}

TEST(ScenarioFile, ForeignOrNewerFileIsNotOk) {
    EXPECT_FALSE(read_scenario_file("").ok);
    EXPECT_FALSE(read_scenario_file("[scenario]\nname=x\n").ok);
    std::string newer = write_scenario_file("x", sample());
    // v2 — правило «Усложнять» (D-100); новее — v3.
    newer.replace(newer.find("v1"), 2, "v3");
    EXPECT_FALSE(read_scenario_file(newer).ok) << "версия новее — не читается";
    EXPECT_TRUE(read_scenario_file("\xEF\xBB\xBF" + write_scenario_file("x", sample())).ok)
        << "метка BOM в начале — тот же файл";
    const ScenarioFile empty = read_scenario_file(std::string(kScenarioVersionLine) +
                                                  "\n[scenario]\nname=Пусто\n[stage.1]\n");
    EXPECT_FALSE(empty.ok) << "этапа без вариантов нет — файл негоден";
    EXPECT_EQ(empty.reset, std::vector<std::string>{"stage.1"});
}

TEST(ScenarioFile, BrokenKeysAndSectionsAreReset) {
    const std::string text = std::string(kScenarioVersionLine) +
                             "\n"
                             "# заметка\n"
                             "[scenario]\n"
                             "name=Испорченный\n"
                             "colour=red\n"  // незнакомый ключ — мимо
                             "[stage.3]\n"  // номера с пропуском — по порядку
                             "attempts=много\n"    // не число — по умолчанию
                             "pass_accuracy=33\n"  // не кратно шагу
                             "[stage.3.variant.2]\n"
                             "stimulus=laser\n"        // не слово опции
                             "size=999\n"              // вне границ
                             "[stage.11.variant.1]\n"  // этапа 11 нет
                             "stimulus=screen\n"
                             "[stage.1.variant.5]\n"  // варианта 5 нет
                             "stimulus=screen\n"
                             "[stage.1.variant.1]\n"
                             "stimulus=sound\n"
                             "stimulus=peek\n"  // повтор — последний
                             "[stage.2.variant.x]\n"
                             "stimulus=screen\n"
                             "[unknown]\n"
                             "name=мимо\n";
    const ScenarioFile f = read_scenario_file(text);
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.name, "Испорченный");
    ASSERT_EQ(f.stages.size(), 2U);
    EXPECT_EQ(f.stages[0].variants.size(), 1U);
    EXPECT_EQ(f.stages[0].variants[0].stimulus, Stimulus::Peek);
    const Stage& third = f.stages[1];
    EXPECT_EQ(third.attempts, kDefaultAttempts);
    EXPECT_EQ(third.pass_accuracy, 0);
    ASSERT_EQ(third.variants.size(), 1U);
    EXPECT_EQ(third.variants[0].stimulus, Stimulus::Target);
    EXPECT_EQ(third.variants[0].target_size, MeasureOptions{}.target_size);
    const std::vector<std::string> expected{"stage.3.attempts", "stage.3.variant.2.stimulus",
                                            "stage.11.variant.1", "stage.1.variant.5", "stage.3"};
    EXPECT_EQ(f.reset, expected);
}

TEST(ScenarioFile, ExtraStagesAndVariantsAreDropped) {
    std::vector<Stage> stages(kMaxStages + 2);
    stages.front().variants.resize(kMaxVariants + 1);
    const ScenarioFile f = read_scenario_file(write_scenario_file("Длинный", stages));
    EXPECT_EQ(static_cast<int>(f.stages.size()), kMaxStages);
    EXPECT_EQ(static_cast<int>(f.stages.front().variants.size()), kMaxVariants);
    const std::vector<std::string> expected{"stage.1.variant.5", "stage.11", "stage.11.variant.1",
                                            "stage.12", "stage.12.variant.1"};
    EXPECT_EQ(f.reset, expected);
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

TEST(ScenarioFile, SettleFromFileProfileOrPreset) {
    std::vector<std::string> reset;
    // Файл прочитан — имя и этапы из него; встроенный без имени — имя набора.
    Scenario s = builtin_scenario(1);
    s.name.clear();
    const std::string text = write_scenario_file("", sample());
    EXPECT_EQ(settle_scenario(s, text, false, reset), ScenarioSource::File);
    EXPECT_EQ(s.name, "Классика");
    EXPECT_EQ(s.stages, sample());
    EXPECT_EQ(reset, std::vector<std::string>{"name"});

    // Файла нет: профиль прежней версии — как прочитан; встроенный — по
    // набору; свой — убрать.
    const Scenario old{.name = "Моя",
                       .stages = {stage_of(preset_options(0, {}))},
                       .builtin = {},
                       .adapt = {},
                       .about = {}};
    Scenario kept = old;
    EXPECT_EQ(settle_scenario(kept, std::nullopt, true, reset), ScenarioSource::Profile);
    EXPECT_EQ(kept, old);
    Scenario builtin{.name = "", .builtin = 4, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(builtin, std::nullopt, false, reset), ScenarioSource::Builtin);
    EXPECT_EQ(builtin.stages, builtin_scenario(4).stages);
    EXPECT_EQ(builtin.name, builtin_scenario(4).name);
    Scenario own{.name = "", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(own, std::nullopt, false, reset), ScenarioSource::Missing);

    // Файл не прочитан: встроенный — по набору, свой — «Классика»; имя из
    // профиля прежней версии остаётся, иначе — пусто.
    Scenario broken = old;
    EXPECT_EQ(settle_scenario(broken, "мусор", true, reset), ScenarioSource::Broken);
    EXPECT_EQ(broken.name, "Моя");
    EXPECT_EQ(broken.stages, builtin_scenario(1).stages);
    Scenario nameless{.name = "", .builtin = {}, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(nameless, "мусор", false, reset), ScenarioSource::Broken);
    EXPECT_TRUE(nameless.name.empty()) << "имя даст список без повтора";
    Scenario dash{.name = "", .builtin = 10, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(dash, "", false, reset), ScenarioSource::Broken);
    EXPECT_EQ(dash.stages, builtin_scenario(10).stages);
    EXPECT_EQ(dash.name, builtin_scenario(10).name);
}

TEST(ScenarioFile, ExportNameAndImport) {
    const LocalTime when{.year = 2026, .month = 10, .day = 22, .hour = 23};
    EXPECT_EQ(scenario_export_name(12, when), "export_scenario_12_20261022.ini");
    EXPECT_TRUE(is_scenario_export("export_scenario_12_20261022.ini"));
    EXPECT_FALSE(is_scenario_export("export_scenario__20261022.ini"));
    EXPECT_FALSE(is_scenario_export("export_scenario_12_2026102.ini"));
    EXPECT_FALSE(is_scenario_export("export_scenario_x_20261022.ini"));
    EXPECT_FALSE(is_scenario_export("export_scenario_12_20261022.txt"));
    // Импорт: этапы — из файла, имя — без повтора, не встроенный, без номера.
    const std::vector<Scenario> list = builtin_scenarios();
    ScenarioFile f = read_scenario_file(write_scenario_file("Классика", sample()));
    const Scenario s = imported_scenario(f, list);
    EXPECT_EQ(s.name, "Классика 2");
    EXPECT_EQ(s.stages, sample());
    EXPECT_FALSE(s.builtin.has_value());
    EXPECT_EQ(s.id, 0);
    f.name.clear();
    EXPECT_EQ(imported_scenario(f, list).name, kCustomScenarioName);
}

TEST(ScenarioFile, AboutKeysRoundTripAndOldFilesReadAsBefore) {
    // Описание, сложность, метки, версия и автор (D-102) — в разделе
    // сценария; версия формата прежняя.
    const ScenarioAbout about{.description = "Перед матчем: щелчок и флик",
                              .difficulty = Difficulty::Medium,
                              .tags = {"разминка", "CS2"},
                              .version = 3,
                              .author = "dpsmpx"};
    const std::string text = write_scenario_file("Разминка", sample(), about);
    EXPECT_TRUE(text.starts_with(std::string(kScenarioVersionLine) +
                                 "\n[scenario]\nname=Разминка\nversion=3\ndifficulty=medium\n"
                                 "description=Перед матчем: щелчок и флик\ntags=разминка, CS2\n"
                                 "author=dpsmpx\n"))
        << text;
    const ScenarioFile f = read_scenario_file(text);
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.about, about);
    EXPECT_TRUE(f.difficulty_set);
    EXPECT_TRUE(f.reset.empty());
    // Пустое — не пишется; файл без ключей — по умолчанию, сложность не задана.
    const std::string plain = write_scenario_file("x", sample());
    EXPECT_EQ(plain.find("description="), std::string::npos);
    EXPECT_EQ(plain.find("tags="), std::string::npos);
    EXPECT_EQ(plain.find("author="), std::string::npos);
    std::string old = plain;
    old.erase(old.find("version=1\n"), 10);
    old.erase(old.find("difficulty=none\n"), 16);
    const ScenarioFile was = read_scenario_file(old);
    ASSERT_TRUE(was.ok);
    EXPECT_EQ(was.about, ScenarioAbout{});
    EXPECT_FALSE(was.difficulty_set);
}

TEST(ScenarioFile, AboutOutOfRangeIsFixed) {
    std::string text = write_scenario_file("x", sample());
    text.replace(text.find("version=1"), 9, "version=-4");
    text.replace(text.find("difficulty=none"), 15,
                 "difficulty=legendary\ndescription=" + std::string(300, 'a') +
                     "\ntags=a, A, , b,c,d,e,f,g\nauthor=\t" + std::string(60, 'z'));
    const ScenarioFile f = read_scenario_file(text);
    ASSERT_TRUE(f.ok);
    EXPECT_EQ(f.about.version, 1);
    EXPECT_EQ(f.about.difficulty, Difficulty::None);
    EXPECT_FALSE(f.difficulty_set);
    EXPECT_EQ(f.about.description, std::string(kMaxDescription, 'a'));
    EXPECT_EQ(f.about.tags, (std::vector<std::string>{"a", "b", "c", "d", "e"}));
    EXPECT_EQ(f.about.author, std::string(kMaxAuthor, 'z'));
    EXPECT_NE(std::ranges::find(f.reset, "version"), f.reset.end());
    EXPECT_NE(std::ranges::find(f.reset, "difficulty"), f.reset.end());
}

TEST(ScenarioFile, BuiltinWithoutDifficultyGetsItsOwn) {
    // Файл встроенного прежней версии — без сложности: у него своя (D-102);
    // записанная игроком «нет» — остаётся.
    Scenario s = builtin_scenario(10);
    std::string old = write_scenario_file(s.name, s.stages);
    old.erase(old.find("difficulty=none\n"), 16);
    s.about = {};
    std::vector<std::string> reset;
    ASSERT_EQ(settle_scenario(s, old, false, reset), ScenarioSource::File);
    EXPECT_EQ(s.about.difficulty, Difficulty::Expert);
    s.about = {};
    ASSERT_EQ(settle_scenario(s, write_scenario_file(s.name, s.stages), false, reset),
              ScenarioSource::File);
    EXPECT_EQ(s.about.difficulty, Difficulty::None);
    // Импорт — со всем о сценарии.
    ScenarioFile f;
    f.ok = true;
    f.stages = s.stages;
    f.about.author = "кто-то";
    EXPECT_EQ(imported_scenario(f, {}).about.author, "кто-то");
}

TEST(ScenarioFile, CatalogProgramSettles) {
    // Программа каталога (D-105): файл — как у всех; файла нет или он не
    // прочитан — этапы, имя и всё о ней из каталога.
    const int warmup = kPresetCount;
    std::vector<std::string> reset;
    Scenario missing{.name = "", .builtin = warmup, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(missing, std::nullopt, false, reset), ScenarioSource::Builtin);
    EXPECT_EQ(missing.stages, catalog_scenario(warmup).stages);
    EXPECT_EQ(missing.name, "Разминка 5 минут");
    EXPECT_EQ(missing.about, catalog_scenario(warmup).about);
    Scenario broken{.name = "", .builtin = warmup + 1, .adapt = {}, .about = {}};
    EXPECT_EQ(settle_scenario(broken, "мусор", false, reset), ScenarioSource::Broken);
    EXPECT_EQ(broken.stages, catalog_scenario(warmup + 1).stages);
    EXPECT_EQ(broken.about.difficulty, Difficulty::Hard);
    // Файл — свой: изменённые игроком этапы и описание остаются.
    Scenario own = catalog_scenario(warmup);
    own.about.description = "моё";
    own.stages.pop_back();
    Scenario read = own;
    read.stages = {};
    read.about = {};
    ASSERT_EQ(
        settle_scenario(read, write_scenario_file(own.name, own.stages, own.about), false, reset),
        ScenarioSource::File);
    EXPECT_EQ(read.stages, own.stages);
    EXPECT_EQ(read.about.description, "моё");
}

}  // namespace
}  // namespace aim::core
