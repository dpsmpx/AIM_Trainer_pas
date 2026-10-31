// Синтаксис для ИИ (D-111): описание языка сценариев — от самой программы:
// каждый ключ опции и правила, границы этапов, пример — код, который
// программа читает строго.

#include "core/ai_syntax.h"

#include <gtest/gtest.h>

#include <format>
#include <string>
#include <vector>

#include "core/adaptive.h"
#include "core/lang.h"
#include "core/option_specs.h"
#include "core/scenario_code.h"
#include "core/scenarios.h"

namespace aim::core {
namespace {

// Примеры — между «```json» и «```».
std::vector<std::string> examples_of(const std::string& text) {
    const std::string open = "```json\n";
    std::vector<std::string> out;
    for (std::size_t from = text.find(open); from != std::string::npos;
         from = text.find(open, from + 1)) {
        const std::size_t begin = from + open.size();
        const std::size_t end = text.find("```", begin);
        if (end == std::string::npos) break;
        out.push_back(text.substr(begin, end - begin));
    }
    return out;
}

TEST(AiSyntax, NamesEveryKeyAndBound) {
    const std::string text = ai_syntax();
    for (const OptionSpec& s : option_specs()) {
        EXPECT_NE(text.find(std::format("- \"{}\": ", s.key)), std::string::npos) << s.key;
        for (const std::string_view w : spec_words(s))
            EXPECT_NE(text.find(w), std::string::npos) << s.key << " " << w;
    }
    for (int i = 0; i < kAdaptOptions; ++i)
        EXPECT_NE(text.find(std::format("  - \"{}\": ", adapt_key(static_cast<AdaptOption>(i)))),
                  std::string::npos);
    for (const char* key :
         {"\"dpaim\"", "\"name\"", "\"version\"", "\"difficulty\"", "\"description\"", "\"tags\"",
          "\"author\"", "\"stages\"", "\"variants\"", "\"pass\"", "\"attempts\"", "\"ramp\""})
        EXPECT_NE(text.find(key), std::string::npos) << key;
    EXPECT_NE(text.find(std::format("1-{} stages", kMaxStages)), std::string::npos);
    EXPECT_NE(text.find(std::format("1-{} variants", kMaxVariants)), std::string::npos);
    // Стимул, у которого опция есть, — от программы: сцена — только у 3D.
    EXPECT_NE(text.find("- \"arena\": "), std::string::npos);
    const std::size_t arena = text.find("- \"arena\": ");
    EXPECT_NE(text.find("only for stimulus peek", arena), std::string::npos);
}

TEST(AiSyntax, ExamplesAreCodeTheProgramReads) {
    for (const Lang language : {Lang::Ru, Lang::En}) {
        set_lang(language);
        const std::vector<std::string> examples = examples_of(ai_syntax());
        ASSERT_EQ(examples.size(), 2U);
        bool staged = false;
        bool ramp = false;
        for (const std::string& example : examples) {
            const ScenarioCode code = read_scenario_code(example, CodeMode::Strict);
            EXPECT_TRUE(code.ok) << (code.error ? code.error->message : std::string());
            staged = staged || code.stages.size() > 1;
            for (const Stage& s : code.stages)
                ramp = ramp || (s.adapt.active() && has_condition(s));
        }
        EXPECT_TRUE(staged) << "пример из нескольких этапов";
        EXPECT_TRUE(ramp) << "пример с условием и «Усложнять»";
    }
    set_lang(Lang::Ru);
}

}  // namespace
}  // namespace aim::core
