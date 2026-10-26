// Каталог встроенных упражнений (D-105): записи — встроенные и программы,
// слова в профиле, программы с этапами, условием и «Усложнять»;
// предустановленные — с номерами меньше нуля и словами в файлах (D-109).

#include "core/catalog.h"

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <vector>

namespace aim::core {
namespace {

TEST(Catalog, EntriesHaveWordsNamesAndAbout) {
    std::set<std::string_view> words;
    for (int i = 0; i < kCatalogSize; ++i) {
        EXPECT_TRUE(words.insert(catalog_word(i)).second) << catalog_word(i);
        EXPECT_EQ(parse_catalog_word(catalog_word(i)), i);
        EXPECT_FALSE(catalog_name(i).empty()) << i;
        EXPECT_FALSE(catalog_description(i).empty()) << i;
        EXPECT_NE(catalog_difficulty(i), Difficulty::None) << i;
        EXPECT_FALSE(catalog_tags(i).empty()) << i;
        EXPECT_LE(catalog_tags(i).size(), static_cast<std::size_t>(kMaxTags)) << i;
    }
    EXPECT_EQ(parse_catalog_word("custom"), std::nullopt);
    // Встроенные — те же слова, что прежде (D-65), и их описание.
    EXPECT_EQ(catalog_word(0), "color");
    EXPECT_EQ(catalog_word(kPresetCount - 1), "vertical");
    EXPECT_EQ(catalog_word(kPresetCount), "warmup5");
    EXPECT_EQ(catalog_name(1), "Классика");
    EXPECT_EQ(catalog_description(1), kPresets[1].description);
    EXPECT_EQ(catalog_difficulty(10), builtin_difficulty(10));
}

TEST(Catalog, PresetEntryIsTheBuiltinWithTags) {
    const Scenario s = catalog_scenario(4);
    const Scenario plain = builtin_scenario(4);
    EXPECT_EQ(s.name, plain.name);
    EXPECT_EQ(s.stages, plain.stages);
    EXPECT_EQ(s.builtin, 4);
    EXPECT_TRUE(s.about.description.empty()) << "описание встроенного — из набора";
    EXPECT_EQ(s.about.tags, (std::vector<std::string>{"2D", "флик"}));
    EXPECT_EQ(s.about.difficulty, Difficulty::Hard);
}

TEST(Catalog, ProgramsHaveTheirStages) {
    const int first = kPresetCount;
    // «Разминка 5 минут»: четыре этапа по минуте без условия.
    const Scenario warmup = catalog_scenario(first);
    EXPECT_EQ(warmup.name, "Разминка 5 минут");
    EXPECT_EQ(warmup.builtin, first);
    ASSERT_EQ(warmup.stages.size(), 4U);
    for (const Stage& st : warmup.stages) {
        EXPECT_FALSE(has_condition(st));
        EXPECT_EQ(st.variants.front().ending, Ending::Time);
        EXPECT_EQ(st.variants.front().duration_s, kProgramStageS);
    }
    EXPECT_EQ(warmup.stages[0].variants.front().stimulus, Stimulus::Screen);
    EXPECT_FALSE(warmup.about.description.empty());
    // «Флики с усложнением»: условие точности и жизнь цели 700 → 300.
    const Scenario flick = catalog_scenario(first + 1);
    ASSERT_EQ(flick.stages.size(), 1U);
    EXPECT_EQ(flick.stages[0].pass_accuracy, kAdaptAccuracy);
    EXPECT_EQ(flick.stages[0].adapt.option, AdaptOption::Lifetime);
    EXPECT_EQ(flick.stages[0].adapt.easy, 700);
    EXPECT_EQ(flick.stages[0].adapt.hard, kMinLifetimeMs);
    // «Слежение с усложнением»: размер, условие по умолчанию.
    const Scenario track = catalog_scenario(first + 2);
    EXPECT_EQ(track.stages[0].adapt.option, AdaptOption::Size);
    EXPECT_EQ(track.stages[0].adapt.hard, kMinTargetSize);
    EXPECT_TRUE(has_condition(track.stages[0]));
    // «Две руки»: две кнопки, затем четыре.
    const Scenario hands = catalog_scenario(first + 3);
    ASSERT_EQ(hands.stages.size(), 2U);
    EXPECT_EQ(hands.stages[1].variants.front().buttons, Buttons::Four);
    // «3D-разминка»: три 3D-этапа.
    const Scenario three = catalog_scenario(first + 4);
    ASSERT_EQ(three.stages.size(), 3U);
    for (const Stage& st : three.stages)
        EXPECT_EQ(st.variants.front().stimulus, Stimulus::Peek);
    // «Чистая реакция»: цвет с пустыми пробами, затем тон.
    const Scenario pure = catalog_scenario(first + 5);
    ASSERT_EQ(pure.stages.size(), 2U);
    EXPECT_TRUE(pure.stages[0].variants.front().catch_trials);
    EXPECT_EQ(pure.stages[1].variants.front().stimulus, Stimulus::Sound);
    // Этапы программ — в границах опций и правил.
    for (int i = first; i < kCatalogSize; ++i) {
        Scenario s = catalog_scenario(i);
        for (Stage& st : s.stages)
            EXPECT_EQ(reset_out_of_range(st), 0) << catalog_word(i);
    }
}

TEST(Catalog, PresetsHaveOwnNumbers) {
    // Предустановленные (D-109): номер меньше нуля — не совпадёт со своим.
    const std::vector<Scenario> presets = preset_scenarios();
    ASSERT_EQ(presets.size(), static_cast<std::size_t>(kCatalogSize));
    for (int i = 0; i < kCatalogSize; ++i) {
        const Scenario& s = presets.at(static_cast<std::size_t>(i));
        EXPECT_EQ(s.id, preset_id(i));
        EXPECT_LT(s.id, 0);
        EXPECT_EQ(s.builtin, i);
        EXPECT_EQ(preset_entry(s.id), i);
        EXPECT_EQ(s.stages, catalog_scenario(i).stages) << catalog_word(i);
    }
    EXPECT_EQ(preset_entry(0), std::nullopt);
    EXPECT_EQ(preset_entry(5), std::nullopt) << "свой";
    EXPECT_EQ(preset_entry(preset_id(kCatalogSize)), std::nullopt);
}

TEST(Catalog, ScenarioRefsAreWordsOrNumbers) {
    // В файлах игрока предустановленный — словом, свой — номером (D-109).
    EXPECT_EQ(scenario_ref(preset_id(0)), "color");
    EXPECT_EQ(scenario_ref(preset_id(kPresetCount)), catalog_word(kPresetCount));
    EXPECT_EQ(scenario_ref(17), "17");
    for (int i = 0; i < kCatalogSize; ++i)
        EXPECT_EQ(parse_scenario_ref(scenario_ref(preset_id(i))), preset_id(i));
    EXPECT_EQ(parse_scenario_ref("17"), 17);
    EXPECT_EQ(parse_scenario_ref("0"), std::nullopt);
    EXPECT_EQ(parse_scenario_ref("-1"), std::nullopt) << "номер предустановленного — не словом";
    EXPECT_EQ(parse_scenario_ref("custom"), std::nullopt);
    EXPECT_EQ(parse_scenario_ref(""), std::nullopt);
}

}  // namespace
}  // namespace aim::core
