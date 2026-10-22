// Файл сценария scenario.ini (D-97): запись и чтение этапов с вариантами,
// испорченные ключи и разделы, чужой и новый файл, ключ сценария.

#include "core/scenario_file.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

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
    const std::string text = write_scenario_file("Разминка", sample(), "\r\n");
    EXPECT_TRUE(text.starts_with(std::string(kScenarioVersionLine) +
                                 "\r\n[scenario]\r\nname=Разминка\r\n\r\n[stage.1]\r\n"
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
    newer.replace(newer.find("v1"), 2, "v2");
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

}  // namespace
}  // namespace aim::core
