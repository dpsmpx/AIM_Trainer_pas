// Код сценария JSON (D-111): сценарий → код → тот же сценарий, автоформат
// стабилен, строгий разбор — ошибка с местом, мягкий — сброс к умолчанию,
// мусор не роняет разбор.

#include "core/scenario_code.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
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

TEST(ScenarioCode, RulesHoldAboutAndNewlineRoundTrip) {
    // «Усложнять» словами опции (D-100), удержание у стрейфа (D-106), всё о
    // сценарии (D-102), перевод строки Windows — туда и обратно.
    std::vector<Stage> stages = sample();
    MeasureOptions yard;
    yard.stimulus = Stimulus::Peek;
    yard.arena = Arena::Yard;
    stages[0].variants.front() = yard;
    stages[0].adapt = {.option = AdaptOption::Range,
                       .easy = static_cast<int>(Range::Near),
                       .hard = static_cast<int>(Range::Far),
                       .steps = 3};
    stages.push_back(stage_of(preset_options(13, {})));
    stages.back().pass_hold = 70;
    const ScenarioAbout about{.description = "Перед матчем: щелчок и флик",
                              .difficulty = Difficulty::Medium,
                              .tags = {"разминка", "CS2"},
                              .version = 3,
                              .author = "dpsmpx"};
    const std::string text = write_scenario_code("Разминка", stages, about, "\r\n");
    EXPECT_NE(text.find("\"ramp\": {\"option\": \"range\", \"easy\": \"near\", \"hard\": \"far\""),
              std::string::npos)
        << text;
    EXPECT_NE(text.find("\"hold\": 70"), std::string::npos) << text;
    EXPECT_EQ(text.find('\n'), text.find("\r\n") + 1) << "строки — через CRLF";
    const ScenarioCode read = read_scenario_code(text, CodeMode::Strict);
    ASSERT_TRUE(read.ok) << (read.error ? read.error->message : "");
    EXPECT_EQ(plain(read.stages), plain(stages));
    EXPECT_EQ(read.about, about);
    // Пустое о сценарии — не пишется; нет ключа — по умолчанию.
    const std::string bare = write_scenario_code("x", sample());
    for (const std::string_view key : {"\"description\"", "\"tags\"", "\"author\""})
        EXPECT_EQ(bare.find(key), std::string::npos) << key;
    const ScenarioCode minimal = read_scenario_code(
        R"({"dpaim": 1, "name": "x", "stages": [{"variants": [{}]}]})", CodeMode::Strict);
    ASSERT_TRUE(minimal.ok);
    EXPECT_EQ(minimal.about, ScenarioAbout{});
}

TEST(ScenarioCode, LenientFixesAboutNameAndCounts) {
    // С диска — мягко: о сценарии — к границам, имя — без управляющих
    // знаков, лишние этапы и варианты — в сторону.
    std::string text = write_scenario_code("  Имя\tс\nпереводом  ", sample());
    text.replace(text.find(R"("difficulty": "none")"), 20, R"("difficulty": "legendary")");
    text.replace(text.find("\"version\": 1"), 12,
                 R"("version": -4, "description": ")" + std::string(300, 'a') +
                     R"(", "tags": ["a", "A", "", "b", "c", "d", "e", "f"], )"
                     "\"author\": \"\\t" +
                     std::string(60, 'z') + "\"");
    const ScenarioCode read = read_scenario_code(text, CodeMode::Lenient);
    ASSERT_TRUE(read.ok) << (read.error ? read.error->message : "");
    EXPECT_EQ(read.name, "Имяспереводом") << "управляющие знаки — вон";
    EXPECT_EQ(read.about.version, 1);
    EXPECT_EQ(read.about.difficulty, Difficulty::None);
    EXPECT_EQ(read.about.description, std::string(kMaxDescription, 'a'));
    EXPECT_EQ(read.about.tags, (std::vector<std::string>{"a", "b", "c", "d", "e"}));
    EXPECT_EQ(read.about.author, std::string(kMaxAuthor, 'z'));
    for (const std::string_view key : {"version", "difficulty", "description", "tags", "author"})
        EXPECT_NE(std::ranges::find(read.reset, key), read.reset.end()) << key;

    std::vector<Stage> many(kMaxStages + 2);
    many.front().variants.resize(kMaxVariants + 1);
    const ScenarioCode cut =
        read_scenario_code(write_scenario_code("Длинный", many), CodeMode::Lenient);
    ASSERT_TRUE(cut.ok);
    EXPECT_EQ(static_cast<int>(cut.stages.size()), kMaxStages);
    EXPECT_EQ(static_cast<int>(cut.stages.front().variants.size()), kMaxVariants);
    EXPECT_EQ(cut.reset, (std::vector<std::string>{"stages", "stage.1"}));
    EXPECT_FALSE(read_scenario_code(write_scenario_code("Длинный", many), CodeMode::Strict).ok);
}

TEST(ScenarioCode, LenientDropsBrokenRampAndHold) {
    // Правило не то — этап без правила; удержание не к шагу — без условия.
    std::vector<Stage> stages{stage_of(preset_options(13, {}))};
    stages[0].pass_hold = 70;
    stages[0].adapt = {.option = AdaptOption::Size, .easy = 40, .hard = 20, .steps = 5};
    const std::string text = write_scenario_code("Стрейф", stages);
    for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{
             {R"("option": "size")", R"("option": "stimulus")"},
             {R"("easy": 40)", R"("easy": "big")"},
             {"\"hard\": 20", "\"hard\": 40"},
             {"\"steps\": 5", "\"steps\": 50"},
             {", \"hard\": 20", ""}}) {
        std::string spoiled = text;
        const std::size_t at = spoiled.find(from);
        ASSERT_NE(at, std::string::npos) << from << "\n" << text;
        spoiled.replace(at, from.size(), to);
        const ScenarioCode read = read_scenario_code(spoiled, CodeMode::Lenient);
        ASSERT_TRUE(read.ok) << to;
        EXPECT_FALSE(read.stages.front().adapt.active()) << to;
        EXPECT_EQ(read.stages.front().pass_hold, 70) << "прочее — как было";
        EXPECT_EQ(read.reset, std::vector<std::string>{"stage.1.ramp"}) << to;
    }
    std::string spoiled = text;
    spoiled.replace(spoiled.find("\"hold\": 70"), 10, "\"hold\": 33");
    const ScenarioCode read = read_scenario_code(spoiled, CodeMode::Lenient);
    ASSERT_TRUE(read.ok);
    EXPECT_EQ(read.stages.front().pass_hold, 0);
    EXPECT_EQ(read.reset, std::vector<std::string>{"stage.1.pass.hold"});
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
    ASSERT_FALSE(f.error) << f.error.value_or(CodeError{}).message;
    const ScenarioCode read = read_scenario_code(f.text, CodeMode::Strict);
    ASSERT_TRUE(read.ok);
    EXPECT_EQ(read.name, "Мой");
    EXPECT_EQ(read.stages.at(0).pass_reaction_ms, 300);
    EXPECT_EQ(read.stages.at(0).attempts, kDefaultAttempts);
    EXPECT_TRUE(f.text.starts_with("{\n  \"dpaim\": 1,\n  \"name\": \"Мой\",\n")) << f.text;
    EXPECT_EQ(format_scenario_code(f.text).text, f.text) << "второй раз — тот же текст";
    // Ошибка — текст как был и место.
    const FormattedCode bad = format_scenario_code(R"({"dpaim": 1, "name": 5})");
    ASSERT_TRUE(bad.error);
    EXPECT_EQ(bad.text, "{\"dpaim\": 1, \"name\": 5}");
    EXPECT_EQ(bad.error.value_or(CodeError{}).place.column, 22) << "«5» — 22-й знак строки";
}

TEST(ScenarioCode, StrictErrorsSayWhatAndWhere) {
    struct Case {
        std::string text;
        std::string_view what;  // часть текста ошибки
        std::string_view at;    // с чего начинается место ошибки
    };
    const std::vector<Case> cases{
        {patched(R"("stimulus": "screen")", R"("stimulus": "laser")"), "«stimulus» — одно из",
         "\"laser\""},
        {patched("\"size\": 30", "\"size\": 500"), "«size» — целое от 20 до 60", "500"},
        {patched("\"size\": 30", "\"sise\": 30"), "Незнакомый ключ «sise»", "\"sise\""},
        {patched("\"catch\": true", "\"catch\": 1"), "true или false", "1"},
        {patched("\"reaction_ms\": 300", "\"reaction_ms\": 305"), "шагом 10", "305"},
        {patched("\"attempts\": 5", "\"attempts\": 0"), "«attempts» — целое от 1 до 10", "0"},
        {patched("\"steps\": 5", "\"steps\": 50"), "«steps» — целое от 2 до 10", "50"},
        {patched("\"version\": 1", "\"version\": 0"), "«version»", "0"},
        {patched(R"("difficulty": "none")", R"("difficulty": "easyy")"), "«difficulty»",
         "\"easyy\""},
        {patched(R"("name": "Разминка")", R"("name": "")"), "Имя пустое", R"("")"},
    };
    for (const Case& c : cases) {
        const ScenarioCode read = read_scenario_code(c.text, CodeMode::Strict);
        EXPECT_FALSE(read.ok) << c.what;
        ASSERT_TRUE(read.error) << c.what;
        const CodeError e = read.error.value_or(CodeError{});
        EXPECT_NE(e.message.find(c.what), std::string::npos) << e.message;
        EXPECT_EQ(std::string_view(c.text).substr(e.place.at, c.at.size()), c.at) << c.what;
        EXPECT_EQ(e.place, place_of(c.text, e.place.at));
    }
}

TEST(ScenarioCode, LenientResetsValuesAndKeepsTheRest) {
    // С диска — мягко: не то значение — по умолчанию, путь — в reset;
    // незнакомый ключ — мимо и тоже в reset.
    std::string text = patched("\"size\": 30", "\"size\": 500");
    text.replace(text.find("\"catch\": true"), 13, "\"catch\": 7");
    text.replace(text.find(R"("name")"), 6, R"("color": 1, "name")");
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
        read_scenario_code(R"({"dpaim": 1, "stages": [{"variants": [{}]}]})", CodeMode::Lenient);
    ASSERT_TRUE(nameless.ok);
    EXPECT_TRUE(nameless.name.empty());
    EXPECT_EQ(nameless.reset, std::vector<std::string>{"name"});
    EXPECT_EQ(nameless.stages, std::vector<Stage>{Stage{}});
}

TEST(ScenarioCode, OtherVersionOrNoStagesIsNotCode) {
    // Не код этой версии и без этапов — не годится и мягко (D-108).
    for (const std::string_view text :
         {std::string_view(R"({"dpaim": 2, "name": "x", "stages": [{"variants": [{}]}]})"),
          std::string_view(R"({"name": "x", "stages": [{"variants": [{}]}]})"),
          std::string_view(R"({"dpaim": 1, "name": "x"})"),
          std::string_view(R"({"dpaim": 1, "name": "x", "stages": []})"),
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
    EXPECT_EQ(broken.error.value_or(CodeError{}).place.line, 3);
    EXPECT_EQ(broken.error.value_or(CodeError{}).place.column, 3);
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
