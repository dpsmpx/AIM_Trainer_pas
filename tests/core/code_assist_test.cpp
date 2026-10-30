// Код сценария в окне «Код» (D-111): подсветка, место ошибки, место
// курсора, подсказки ключей и значений, заготовки, автоформат с курсором.

#include "core/code_assist.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/scenarios.h"

namespace aim::core {
namespace {

// Текст без «|» и где он стоял.
struct Marked {
    std::string text;
    std::size_t caret = 0;
};
Marked marked(std::string text) {
    const std::size_t bar = text.find('|');
    text.erase(bar, 1);
    return {.text = std::move(text), .caret = bar};
}

CodeContext context(const std::string& text) {
    const Marked m = marked(text);
    return code_context(m.text, m.caret);
}

std::vector<CodeHint> hints(const std::string& text) {
    const Marked m = marked(text);
    return code_hints(m.text, m.caret);
}

std::vector<std::string> labels(const std::vector<CodeHint>& hints) {
    std::vector<std::string> out;
    out.reserve(hints.size());
    for (const CodeHint& h : hints)
        out.push_back(h.label);
    return out;
}

bool has(const std::vector<std::string>& list, std::string_view item) {
    return std::ranges::find(list, item) != list.end();
}

// Копия подсказки с подписью label (список бывает временным); нет —
// пустая.
CodeHint find_hint(const std::vector<CodeHint>& hints, std::string_view label) {
    const auto it = std::ranges::find(hints, label, &CodeHint::label);
    return it == hints.end() ? CodeHint{} : *it;
}

// Сценарий для заготовок: этап смены цвета без условия и этап цели с
// условием.
std::string sample_code() {
    const Stage screen = stage_of({.stimulus = Stimulus::Screen});
    Stage target;
    target.pass_accuracy = 80;
    return write_scenario_code("Разминка", std::vector<Stage>{screen, target});
}

TEST(CodeAssist, HighlightsKeysStringsNumbersAndWords) {
    const std::string line = R"(  "size": -40, "stimulus": "target", "moving": true}  "abc)";
    const std::vector<CodeSpan> spans = highlight_line(line);
    const auto piece = [&](const CodeSpan& s) { return line.substr(s.begin, s.end - s.begin); };
    ASSERT_EQ(spans.size(), 13U);
    EXPECT_EQ(spans[0], (CodeSpan{.begin = 2, .end = 8, .token = CodeToken::Key}));
    EXPECT_EQ(piece(spans[1]), ":");
    EXPECT_EQ(spans[1].token, CodeToken::Punct);
    EXPECT_EQ(piece(spans[2]), "-40");
    EXPECT_EQ(spans[2].token, CodeToken::Number);
    EXPECT_EQ(spans[4].token, CodeToken::Key);
    EXPECT_EQ(piece(spans[6]), R"("target")");
    EXPECT_EQ(spans[6].token, CodeToken::String);
    EXPECT_EQ(piece(spans[10]), "true");
    EXPECT_EQ(spans[10].token, CodeToken::Word);
    EXPECT_EQ(piece(spans[12]), R"("abc)") << "строка без конца — до конца строки";
    EXPECT_EQ(spans[12].token, CodeToken::String);
    EXPECT_TRUE(highlight_line("   ").empty());
}

TEST(CodeAssist, ErrorRangeCoversTheValue) {
    const std::string text = R"({"name": 5, "stimulus": "laser"})";
    EXPECT_EQ(error_range(text, text.find('5')),
              (std::pair<std::size_t, std::size_t>{text.find('5'), text.find('5') + 1}));
    const std::size_t laser = text.find(R"("laser")");
    EXPECT_EQ(error_range(text, laser), (std::pair<std::size_t, std::size_t>{laser, laser + 7}));
    EXPECT_EQ(error_range(text, 0), (std::pair<std::size_t, std::size_t>{0, 1}));
    EXPECT_EQ(error_range(text, text.size()),
              (std::pair<std::size_t, std::size_t>{text.size(), text.size()}));
}

TEST(CodeAssist, ContextFindsScopeKeyAndValue) {
    EXPECT_EQ(context("|{}").scope, CodeScope::None);
    const CodeContext root = context(R"({"dpaim": 1, |})");
    EXPECT_EQ(root.scope, CodeScope::Root);
    EXPECT_TRUE(root.key);
    EXPECT_FALSE(root.comma_before);
    ASSERT_EQ(root.members.size(), 1U);
    EXPECT_EQ(root.members[0], (std::pair<std::string, std::string>{"dpaim", "1"}));
    EXPECT_TRUE(context(R"({"dpaim": 1 |})").comma_before) << "после значения — нужна запятая";
    EXPECT_EQ(context(R"({"tags": [|]})").scope, CodeScope::Tags);

    const CodeContext stage = context(R"({"stages": [{"variants": [{}]}, {|}]})");
    EXPECT_EQ(stage.scope, CodeScope::Stage);
    EXPECT_EQ(stage.stage, 1);

    const Marked typed = marked(R"({"stages": [{"variants": [{"stimulus": "screen", "ca|"}]}]})");
    const CodeContext key = code_context(typed.text, typed.caret);
    EXPECT_EQ(key.scope, CodeScope::Variant);
    EXPECT_EQ(key.stage, 0);
    EXPECT_EQ(key.variant, 0);
    EXPECT_TRUE(key.key);
    EXPECT_EQ(key.prefix, "ca");
    EXPECT_EQ(typed.text.substr(key.from, key.to - key.from), R"("ca")");
    ASSERT_EQ(key.members.size(), 1U) << "набираемый ключ — не член";
    EXPECT_EQ(key.members[0].second, "screen");

    const CodeContext value = context(R"({"stages": [{"variants": [{"stimulus": "sc|"}]}]})");
    EXPECT_FALSE(value.key);
    EXPECT_EQ(value.name, "stimulus");
    EXPECT_EQ(value.prefix, "sc");

    const CodeContext pass =
        context(R"({"stages": [{"pass": {"accuracy": |}, "variants": [{}]}]})");
    EXPECT_EQ(pass.scope, CodeScope::Pass);
    EXPECT_EQ(pass.name, "accuracy");
    const CodeContext ramp = context(R"({"stages": [{"ramp": {"option": "range", "easy": |}}]})");
    EXPECT_EQ(ramp.scope, CodeScope::Ramp);
    EXPECT_EQ(ramp.name, "easy");

    // Члены объекта — и после курсора; следующий ключ — нужна запятая.
    const CodeContext around =
        context(R"({"stages": [{"variants": [{"size": 30, | "stimulus": "screen"}]}]})");
    EXPECT_TRUE(around.key);
    EXPECT_TRUE(around.comma_after);
    EXPECT_EQ(around.members.size(), 2U);
}

TEST(CodeAssist, KeyHintsAreOnlyWhatFitsHere) {
    // У смены цвета нет размера цели; что уже есть — не подсказывается.
    const std::vector<CodeHint> screen =
        hints(R"({"stages": [{"variants": [{"stimulus": "screen", |}]}]})");
    const std::vector<std::string> keys = labels(screen);
    EXPECT_TRUE(has(keys, "catch"));
    EXPECT_FALSE(has(keys, "size"));
    EXPECT_FALSE(has(keys, "stimulus"));
    const CodeHint c = find_hint(screen, "catch");
    ASSERT_EQ(c.label, "catch");
    EXPECT_NE(c.about.find("Пустые пробы"), std::string::npos) << c.about;
    EXPECT_NE(c.about.find("true или false"), std::string::npos) << c.about;
    // Набранное начало отбирает.
    for (const std::string& k :
         labels(hints(R"({"stages": [{"variants": [{"stimulus": "screen", "CA|"}]}]})")))
        EXPECT_TRUE(k.starts_with("ca")) << k;
    // Ключи этапа, условия и сценария.
    EXPECT_EQ(labels(hints(R"({"stages": [{|}]})")),
              (std::vector<std::string>{"pass", "attempts", "ramp", "variants"}));
    EXPECT_EQ(labels(hints(R"({"stages": [{"pass": {"accuracy": 80, |}}]})")),
              (std::vector<std::string>{"reaction_ms", "hold"}));
    const std::vector<std::string> root = labels(hints(R"({"dpaim": 1, |})"));
    EXPECT_TRUE(has(root, "stages"));
    EXPECT_FALSE(has(root, "dpaim"));
    const CodeHint size = find_hint(hints(R"({"stages": [{"variants": [{|}]}]})"), "size");
    ASSERT_EQ(size.label, "size");
    EXPECT_NE(size.about.find("целое от 20 до 60"), std::string::npos) << size.about;
}

TEST(CodeAssist, KeyHintInsertsDefaultAndCommas) {
    const Marked m = marked(R"({"stages": [{"variants": [{"stimulus": "screen", "ca|"}]}]})");
    const std::vector<CodeHint> found = code_hints(m.text, m.caret);
    const CodeHint c = find_hint(found, "catch");
    ASSERT_EQ(c.label, "catch");
    TextEdit edit(m.text);
    apply_hint(edit, c);
    EXPECT_EQ(edit.text(),
              R"({"stages": [{"variants": [{"stimulus": "screen", "catch": false}]}]})");
    EXPECT_EQ(edit.selected(), "false") << "значение по умолчанию — выделено";
    // Нет запятой перед — с ней; дальше ещё ключ — и после.
    const CodeHint name = find_hint(hints(R"({"dpaim": 1 |})"), "name");
    ASSERT_EQ(name.label, "name");
    EXPECT_EQ(name.insert, R"(, "name": "")");
    EXPECT_EQ(name.select, 0U);
    EXPECT_EQ(name.insert.substr(name.caret), "\"") << "курсор — в кавычках";
    const CodeHint lives = find_hint(
        hints(R"({"stages": [{"variants": [{"size": 30, | "stimulus": "target"}]}]})"), "lives");
    ASSERT_EQ(lives.label, "lives");
    EXPECT_EQ(lives.insert, R"("lives": 15,)");
    // Имя ключа с «:» — меняется только оно.
    const CodeHint renamed =
        find_hint(hints(R"({"stages": [{"variants": [{"siz|": 30}]}]})"), "size");
    ASSERT_EQ(renamed.label, "size");
    EXPECT_EQ(renamed.insert, R"("size")");
}

TEST(CodeAssist, ValueHintsWordsFlagsAndNumbers) {
    const Marked m = marked(R"({"stages": [{"variants": [{"stimulus": "sc|"}]}]})");
    const std::vector<CodeHint> words = code_hints(m.text, m.caret);
    ASSERT_EQ(labels(words), std::vector<std::string>{"screen"});
    EXPECT_EQ(words[0].about, "смена цвета окна");
    TextEdit edit(m.text);
    apply_hint(edit, words[0]);
    EXPECT_EQ(edit.text(), R"({"stages": [{"variants": [{"stimulus": "screen"}]}]})");
    EXPECT_EQ(edit.text().substr(edit.caret(), 1), "}") << "курсор — за словом";

    EXPECT_EQ(labels(hints(R"({"stages": [{"variants": [{"moving": |}]}]})")),
              (std::vector<std::string>{"true", "false"}));
    const std::vector<CodeHint> size = hints(R"({"stages": [{"variants": [{"size": 4|}]}]})");
    ASSERT_EQ(size.size(), 1U) << "у числа — одна подсказка с границами";
    EXPECT_EQ(size[0].label, "40");
    EXPECT_NE(size[0].about.find("от 20 до 60"), std::string::npos);
    EXPECT_EQ(size[0].select, size[0].insert.size()) << "число выделено — набор его заменит";

    const std::vector<CodeHint> levels = hints(R"({"difficulty": "|"})");
    ASSERT_EQ(levels.size(), static_cast<std::size_t>(kDifficulties));
    EXPECT_EQ(find_hint(levels, "easy").about, "лёгкая");
    EXPECT_EQ(labels(hints(R"({"stages": [{"ramp": {"option": "range", "easy": |}}]})")),
              (std::vector<std::string>{"near", "mid", "far"}));
    const std::vector<CodeHint> steps = hints(R"({"stages": [{"ramp": {"steps": |}}]})");
    ASSERT_EQ(steps.size(), 1U);
    EXPECT_EQ(steps[0].label, std::to_string(kDefaultAdaptSteps));
    EXPECT_TRUE(hints(R"({"name": "|"})").empty()) << "у имени — подсказок нет";
}

TEST(CodeAssist, SnippetsChangeTheScenarioAndPlaceTheCaret) {
    const std::string text = sample_code();
    const std::size_t in_first = text.find("\"screen\"");
    // «+ этап» — после этапа курсора, его вариант без условия.
    const CodeChange added = insert_snippet(text, in_first, Snippet::Stage);
    ASSERT_FALSE(added.error) << added.error.value_or(CodeError{}).message;
    const ScenarioCode three = read_scenario_code(added.text, CodeMode::Strict);
    ASSERT_TRUE(three.ok);
    ASSERT_EQ(three.stages.size(), 3U);
    EXPECT_EQ(three.stages[1], stage_of({.stimulus = Stimulus::Screen}));
    EXPECT_EQ(added.text[added.caret], '{');
    EXPECT_EQ(code_context(added.text, added.caret + 1).stage, 1) << "курсор — в новом этапе";

    // «+ вариант» — копия варианта курсора.
    const CodeChange variant = insert_snippet(text, in_first, Snippet::Variant);
    ASSERT_FALSE(variant.error);
    const ScenarioCode two = read_scenario_code(variant.text, CodeMode::Strict);
    ASSERT_EQ(two.stages[0].variants.size(), 2U);
    EXPECT_EQ(two.stages[0].variants[1], two.stages[0].variants[0]);
    EXPECT_EQ(code_context(variant.text, variant.caret + 1).variant, 1);

    // «+ условие» и «+ усложнять»; второй раз — отказ, код прежний.
    const CodeChange pass = insert_snippet(text, in_first, Snippet::Condition);
    ASSERT_FALSE(pass.error);
    EXPECT_TRUE(has_condition(read_scenario_code(pass.text, CodeMode::Strict).stages[0]));
    EXPECT_EQ(pass.text[pass.caret], '{');
    const CodeChange again = insert_snippet(pass.text, pass.caret, Snippet::Condition);
    ASSERT_TRUE(again.error);
    EXPECT_EQ(again.error.value_or(CodeError{}).message, "У этапа уже есть условие");
    EXPECT_EQ(again.text, pass.text);
    const std::size_t in_second = text.rfind("\"target\"");
    const CodeChange ramp = insert_snippet(text, in_second, Snippet::Ramp);
    ASSERT_FALSE(ramp.error);
    EXPECT_TRUE(read_scenario_code(ramp.text, CodeMode::Strict).stages[1].adapt.active());
    EXPECT_TRUE(insert_snippet(ramp.text, ramp.caret, Snippet::Ramp).error);

    // Вне этапа — у последнего.
    const CodeChange last = insert_snippet(text, 0, Snippet::Variant);
    ASSERT_FALSE(last.error);
    EXPECT_EQ(read_scenario_code(last.text, CodeMode::Strict).stages[1].variants.size(), 2U);

    // Пределы и код с ошибкой.
    const std::string full =
        write_scenario_code("Длинный", std::vector<Stage>(static_cast<std::size_t>(kMaxStages)));
    const CodeChange over = insert_snippet(full, 0, Snippet::Stage);
    ASSERT_TRUE(over.error);
    EXPECT_NE(over.error.value_or(CodeError{}).message.find("не больше 10"), std::string::npos);
    std::string broken = text;
    broken.erase(broken.rfind('}'));
    const CodeChange bad = insert_snippet(broken, 0, Snippet::Stage);
    ASSERT_TRUE(bad.error);
    EXPECT_EQ(bad.text, broken);
}

TEST(CodeAssist, FormatKeepsTheCaretAtItsValue) {
    const std::string pretty = sample_code();
    std::string compact;
    bool in_string = false;
    for (const char c : pretty) {
        if (c == '"') in_string = !in_string;
        if (in_string || (c != ' ' && c != '\n')) compact += c;
    }
    const std::size_t caret = compact.find("\"target\"");
    const CodeChange f = format_code(compact, caret);
    ASSERT_FALSE(f.error);
    EXPECT_EQ(f.text, pretty);
    EXPECT_EQ(f.caret, pretty.find("\"target\""));
    const CodeChange bad = format_code("{\"dpaim\": 1", 3);
    ASSERT_TRUE(bad.error);
    EXPECT_EQ(bad.text, "{\"dpaim\": 1");
    EXPECT_EQ(bad.caret, 3U);
}

TEST(CodeAssist, AnyCaretAndAnyPieceAreSafe) {
    // Код набирают — он почти всегда с ошибкой: любое место курсора и
    // обрывок дают ответ, а не падение (ASan в полной проверке).
    const std::string text = sample_code();
    for (std::size_t n = 0; n <= text.size(); ++n) {
        const std::string piece = text.substr(0, n);
        for (const std::size_t caret : {n / 2, n}) {
            for (const CodeHint& h : code_hints(piece, caret)) {
                EXPECT_LE(h.from, h.to);
                EXPECT_LE(h.to, piece.size());
                EXPECT_LE(h.caret + h.select, h.insert.size());
            }
        }
        (void)code_context(text, n);
        (void)highlight_line(piece);
        (void)error_range(piece, n / 2);
    }
}

}  // namespace
}  // namespace aim::core
