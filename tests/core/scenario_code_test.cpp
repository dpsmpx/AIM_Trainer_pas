// Код сценария JSON (D-111): сценарий → код → тот же сценарий, автоформат
// стабилен, строгий разбор — ошибка с местом, мягкий — сброс к умолчанию,
// мусор не роняет разбор.

#include "core/scenario_code.h"

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.h"

namespace aim::core {
namespace {

// Этапы, как их видит замер: скрытые опции — по умолчанию (normalized).
std::vector<Stage> plain(const std::vector<Stage>& stages) {
    std::vector<Stage> out;
    out.reserve(stages.size());
    for (const Stage& s : stages)
        out.push_back(normalized_stage(s));
    return out;
}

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
    second.adapt = default_adaptation(AdaptOption::Lifetime, second.variants.front());
    return {first, second};
}

// Код сценария с заменой первого from на to.
std::string patched(std::string_view from, std::string_view to) {
    std::string text = write_scenario_code("Разминка", sample());
    const std::size_t at = text.find(from);
    EXPECT_NE(at, std::string::npos) << from;
    if (at != std::string::npos) text.replace(at, from.size(), to);
    return text;
}

TEST(ScenarioCode, EveryCatalogScenarioRoundTrips) {
    // Любой сценарий → код → тот же: этапы — как у замера, имя и всё о нём.
    for (int i = 0; i < kCatalogSize; ++i) {
        const Scenario s = catalog_scenario(i);
        const std::string text = write_scenario_code(s.name, s.stages, s.about);
        const ScenarioCode read = read_scenario_code(text, CodeMode::Strict);
        ASSERT_TRUE(read.ok) << catalog_word(i) << ": "
                             << (read.error ? read.error->message : std::string{}) << "\n"
                             << text;
        EXPECT_EQ(read.name, s.name);
        EXPECT_EQ(read.about, s.about) << catalog_word(i);
        EXPECT_EQ(plain(read.stages), plain(s.stages)) << catalog_word(i);
        EXPECT_TRUE(read.reset.empty());
        // Автоформат стабилен: прочитанное пишется тем же текстом.
        EXPECT_EQ(write_scenario_code(read.name, read.stages, read.about), text);
    }
    const ScenarioCode read =
        read_scenario_code(write_scenario_code("Разминка", sample()), CodeMode::Strict);
    ASSERT_TRUE(read.ok);
    EXPECT_EQ(plain(read.stages), plain(sample()));
    EXPECT_EQ(read.stages[1].adapt, sample()[1].adapt);
}

TEST(ScenarioCode, FormatKeepsOrderIndentAndShortLines) {
    // Версия — первой, отступ — два пробела, короткое — в строку (метки),
    // длинное — по строкам (вариант шире kCodeWidth); у варианта — только
    // опции замера; без условия — без «pass» и попыток.
    ScenarioAbout about;
    about.difficulty = Difficulty::Hard;
    about.tags = {"флик", "усложнение"};
    const std::vector<Stage> stages{stage_of({.stimulus = Stimulus::Screen})};
    const std::string text = write_scenario_code("Цвет", stages, about);
    EXPECT_EQ(text,
              "{\n"
              "  \"dpaim\": 1,\n"
              "  \"name\": \"Цвет\",\n"
              "  \"version\": 1,\n"
              "  \"difficulty\": \"hard\",\n"
              "  \"tags\": [\"флик\", \"усложнение\"],\n"
              "  \"stages\": [\n"
              "    {\n"
              "      \"variants\": [\n"
              "        {\n"
              "          \"stimulus\": \"screen\",\n"
              "          \"choice\": \"left\",\n"
              "          \"catch\": false,\n"
              "          \"cue\": false,\n"
              "          \"ending\": \"lives\",\n"
              "          \"lives\": 15\n"
              "        }\n"
              "      ]\n"
              "    }\n"
              "  ]\n"
              "}\n")
        << text;
}

TEST(ScenarioCode, ReformatsHandWrittenCode) {
    // Вставленное или набранное вручную — тем же порядком и отступом.
    const std::string messy =
        "{\"stages\":[{\"variants\":[{\"stimulus\":\"screen\"}],\"pass\":{\"reaction_ms\":300}}],"
        "\"name\":\"  Мой  \",\"dpaim\":1}";
    const FormattedCode f = format_scenario_code(messy);
    ASSERT_FALSE(f.error) << f.error->message;
    const ScenarioCode read = read_scenario_code(f.text, CodeMode::Strict);
    ASSERT_TRUE(read.ok);
    EXPECT_EQ(read.name, "Мой");
    EXPECT_EQ(read.stages.at(0).pass_reaction_ms, 300);
    EXPECT_EQ(read.stages.at(0).attempts, kDefaultAttempts);
    EXPECT_TRUE(f.text.starts_with("{\n  \"dpaim\": 1,\n  \"name\": \"Мой\",\n")) << f.text;
    EXPECT_EQ(format_scenario_code(f.text).text, f.text) << "второй раз — тот же текст";
    // Ошибка — текст как был и место.
    const FormattedCode bad = format_scenario_code("{\"dpaim\": 1, \"name\": 5}");
    ASSERT_TRUE(bad.error);
    EXPECT_EQ(bad.text, "{\"dpaim\": 1, \"name\": 5}");
    EXPECT_EQ(bad.error->place.column, 22) << "«5» — 22-й знак строки";
}

TEST(ScenarioCode, StrictErrorsSayWhatAndWhere) {
    struct Case {
        std::string text;
        std::string_view what;  // часть текста ошибки
        std::string_view at;    // с чего начинается место ошибки
    };
    const std::vector<Case> cases{
        {patched("\"stimulus\": \"screen\"", "\"stimulus\": \"laser\""), "«stimulus» — одно из",
         "\"laser\""},
        {patched("\"size\": 30", "\"size\": 500"), "«size» — целое от 20 до 60", "500"},
        {patched("\"size\": 30", "\"sise\": 30"), "Незнакомый ключ «sise»", "\"sise\""},
        {patched("\"catch\": true", "\"catch\": 1"), "true или false", "1"},
        {patched("\"reaction_ms\": 300", "\"reaction_ms\": 305"), "шагом 10", "305"},
        {patched("\"attempts\": 5", "\"attempts\": 0"), "«attempts» — целое от 1 до 10", "0"},
        {patched("\"steps\": 5", "\"steps\": 50"), "«steps» — целое от 2 до 10", "50"},
        {patched("\"version\": 1", "\"version\": 0"), "«version»", "0"},
        {patched("\"difficulty\": \"none\"", "\"difficulty\": \"easyy\""), "«difficulty»",
         "\"easyy\""},
        {patched("\"name\": \"Разминка\"", "\"name\": \"\""), "Имя пустое", "\"\""},
    };
    for (const Case& c : cases) {
        const ScenarioCode read = read_scenario_code(c.text, CodeMode::Strict);
        EXPECT_FALSE(read.ok) << c.what;
        ASSERT_TRUE(read.error) << c.what;
        EXPECT_NE(read.error->message.find(c.what), std::string::npos) << read.error->message;
        EXPECT_EQ(std::string_view(c.text).substr(read.error->place.at, c.at.size()), c.at)
            << c.what;
        EXPECT_EQ(read.error->place, place_of(c.text, read.error->place.at));
    }
}

TEST(ScenarioCode, LenientResetsValuesAndKeepsTheRest) {
    // С диска — мягко: не то значение — по умолчанию, путь — в reset;
    // незнакомый ключ — мимо и тоже в reset.
    std::string text = patched("\"size\": 30", "\"size\": 500");
    text.replace(text.find("\"catch\": true"), 13, "\"catch\": 7");
    text.replace(text.find("\"name\""), 6, "\"color\": 1, \"name\"");
    const ScenarioCode read = read_scenario_code(text, CodeMode::Lenient);
    ASSERT_TRUE(read.ok) << (read.error ? read.error->message : "");
    EXPECT_EQ(read.reset, (std::vector<std::string>{"color", "stage.1.variant.1.catch",
                                                    "stage.2.variant.1.size"}));
    EXPECT_FALSE(read.stages[0].variants[0].catch_trials);
    EXPECT_EQ(read.stages[1].variants[0].target_size, MeasureOptions{}.target_size);
    EXPECT_EQ(read.stages[1].variants[1].action, Action::Hover) << "прочее — как было";
    EXPECT_FALSE(read.error);
    // Нет имени — пусто: его даст список.
    const ScenarioCode nameless =
        read_scenario_code("{\"dpaim\": 1, \"stages\": [{\"variants\": [{}]}]}", CodeMode::Lenient);
    ASSERT_TRUE(nameless.ok);
    EXPECT_TRUE(nameless.name.empty());
    EXPECT_EQ(nameless.reset, std::vector<std::string>{"name"});
    EXPECT_EQ(nameless.stages, std::vector<Stage>{Stage{}});
}

TEST(ScenarioCode, OtherVersionOrNoStagesIsNotCode) {
    // Не код этой версии и без этапов — не годится и мягко (D-108).
    for (const std::string_view text :
         {std::string_view("{\"dpaim\": 2, \"name\": \"x\", \"stages\": [{\"variants\": [{}]}]}"),
          std::string_view("{\"name\": \"x\", \"stages\": [{\"variants\": [{}]}]}"),
          std::string_view("{\"dpaim\": 1, \"name\": \"x\"}"),
          std::string_view("{\"dpaim\": 1, \"name\": \"x\", \"stages\": []}"),
          std::string_view("[1, 2]"), std::string_view("# DP AIM Trainer scenario v2\n[scenario]"),
          std::string_view("")}) {
        for (const CodeMode mode : {CodeMode::Strict, CodeMode::Lenient}) {
            const ScenarioCode read = read_scenario_code(text, mode);
            EXPECT_FALSE(read.ok) << text;
            EXPECT_TRUE(read.error) << text;
        }
    }
    const ScenarioCode broken =
        read_scenario_code("{\n  \"dpaim\": 1,\n  oops\n}", CodeMode::Strict);
    ASSERT_TRUE(broken.error);
    EXPECT_EQ(broken.error->place.line, 3);
    EXPECT_EQ(broken.error->place.column, 3);
}

TEST(ScenarioCode, GarbageDoesNotBreakParsing) {
    // Любой обрывок кода и испорченные байты — ответ, а не падение.
    const std::string text = write_scenario_code("Разминка", sample());
    for (std::size_t n = 0; n < text.size(); ++n) {
        (void)read_scenario_code(text.substr(0, n), CodeMode::Strict);
        (void)read_scenario_code(text.substr(0, n), CodeMode::Lenient);
        std::string spoiled = text;
        spoiled[n] = static_cast<char>((spoiled[n] * 7 + 13) & 0xFF);
        (void)read_scenario_code(spoiled, CodeMode::Lenient);
        (void)format_scenario_code(spoiled);
    }
    const std::string deep(10'000, '[');
    EXPECT_FALSE(read_scenario_code(deep, CodeMode::Strict).ok);
}

TEST(ScenarioCode, PlaceCountsLinesAndCharacters) {
    const std::string_view text = "{\n  \"имя\": 1}";
    EXPECT_EQ(place_of(text, 0), (CodePlace{.at = 0, .line = 1, .column = 1}));
    const std::size_t one = text.find('1');
    EXPECT_EQ(place_of(text, one), (CodePlace{.at = one, .line = 2, .column = 10}))
        << "столбец — в знаках, не в байтах";
    EXPECT_EQ(place_of(text, 999).at, text.size());
}

}  // namespace
}  // namespace aim::core
