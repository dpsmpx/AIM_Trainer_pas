#include "core/ai_syntax.h"

#include <format>
#include <string_view>
#include <vector>

#include "core/adaptive.h"
#include "core/catalog.h"
#include "core/json.h"
#include "core/option_specs.h"
#include "core/scenario_code.h"
#include "core/scenarios.h"

namespace aim::core {

namespace {

std::string joined(const std::vector<std::string>& parts, std::string_view separator) {
    std::string out;
    for (const std::string& p : parts) {
        if (!out.empty()) out += separator;
        out += p;
    }
    return out;
}

// Стимулы, у которых опция s относится к замеру хоть при одной сцене,
// окончании, перебежке и действии: спрашивается сама программа
// (spec_applies). У всех — пусто.
std::string applies_to(const OptionSpec& s) {
    const OptionSpec* stimulus = find_option_spec("stimulus");
    const OptionSpec* arena = find_option_spec("arena");
    const OptionSpec* ending = find_option_spec("ending");
    const OptionSpec* dash = find_option_spec("dash");
    const OptionSpec* action = find_option_spec("action");
    if (stimulus == nullptr || arena == nullptr || ending == nullptr || dash == nullptr ||
        action == nullptr)
        return {};
    std::vector<std::string> out;
    const std::vector<std::string_view> stimuli = spec_words(*stimulus);
    for (const std::string_view st : stimuli) {
        bool applies = false;
        for (const std::string_view ar : spec_words(*arena))
            for (const std::string_view en : spec_words(*ending))
                for (const std::string_view da : spec_words(*dash))
                    for (const std::string_view ac : spec_words(*action)) {
                        MeasureOptions o;
                        (void)apply_option("stimulus", st, o);
                        (void)apply_option("arena", ar, o);
                        (void)apply_option("ending", en, o);
                        (void)apply_option("dash", da, o);
                        (void)apply_option("action", ac, o);
                        applies = applies || spec_applies(o, s);
                    }
        if (applies) out.emplace_back(st);
    }
    if (out.size() == stimuli.size()) return {};
    return joined(out, ", ");
}

std::string option_line(const OptionSpec& s) {
    std::vector<std::string> words;
    for (const std::string_view w : spec_words(s))
        words.emplace_back(w);
    std::string values;
    switch (s.type) {
        case OptionType::Word: values = joined(words, " | "); break;
        case OptionType::Flag: values = "true | false"; break;
        case OptionType::Number: values = std::format("integer {}..{}", s.min, s.max); break;
    }
    const std::string where = applies_to(s);
    return std::format("- \"{}\": {} (default {}){} - {}\n", s.key, values,
                       write_json(option_value_json(MeasureOptions{}, s)),
                       where.empty() ? "" : std::format("; only for stimulus {}", where), s.about);
}

std::string ramp_line(AdaptOption o) {
    const AdaptLimits l = adapt_limits(o);
    std::string values;
    if (o == AdaptOption::Range || o == AdaptOption::Dash) {
        std::vector<std::string> words;
        for (int v = l.min; v <= l.max; v += l.step)
            words.push_back(adapt_word(o, v));
        values = joined(words, " | ") + ", in this order from easy to hard";
    } else {
        values = std::format("integer {}..{} in steps of {}", l.min, l.max, l.step);
    }
    return std::format("  - \"{}\": {}\n", adapt_key(o), values);
}

// Запись каталога entry кодом: имя, описание и метки — на языке
// интерфейса.
std::string entry_code(int entry) {
    const Scenario s = catalog_scenario(entry);
    ScenarioAbout about = s.about;
    about.description = catalog_description(entry);
    about.tags = catalog_tags(entry);
    about.difficulty = catalog_difficulty(entry);
    return write_scenario_code(scenario_title(s), s.stages, about);
}

// Примеры — из каталога: первая запись с условием и «Усложнять» и первая
// программа из нескольких этапов.
std::string examples() {
    std::string out;
    bool ramp_shown = false;
    bool stages_shown = false;
    for (int i = 0; i < kCatalogSize; ++i) {
        const Scenario s = catalog_scenario(i);
        bool ramp = false;
        for (const Stage& st : s.stages)
            ramp = ramp || (st.adapt.active() && has_condition(st));
        const bool staged = s.stages.size() > 1;
        if ((ramp && !ramp_shown) || (staged && !stages_shown)) {
            out += "```json\n" + entry_code(i) + "```\n\n";
            ramp_shown = ramp_shown || ramp;
            stages_shown = stages_shown || staged;
        }
    }
    return out;
}

}  // namespace

std::string ai_syntax() {
    std::vector<std::string> levels;
    levels.reserve(kDifficulties);
    for (int i = 0; i < kDifficulties; ++i)
        levels.emplace_back(difficulty_word(static_cast<Difficulty>(i)));
    std::vector<std::string> ramps;
    ramps.reserve(kAdaptOptions);
    for (int i = 0; i < kAdaptOptions; ++i)
        ramps.emplace_back(adapt_key(static_cast<AdaptOption>(i)));

    std::string out = std::format(
        "# DP AIM Trainer scenario code (.dpaim), version {0}\n\n"
        "DP AIM Trainer is a reaction time trainer and warm-up for shooters. A scenario is a "
        "training session: stages played in order, each stage is a measurement with the options "
        "below. Write one scenario for the player's request. Answer with the scenario code only: "
        "one JSON object in a single code block, without comments. The player pastes it into the "
        "\"Code\" window of the program's Builder; the program checks it and shows an error with "
        "its line and column.\n\n"
        "## Rules\n\n"
        "- The first key is \"dpaim\": {0}. \"name\" and \"stages\" are required; every stage "
        "has \"variants\" with at least one variant.\n"
        "- Keys and words exactly as listed here, in Latin letters; an unknown key or word is an "
        "error.\n"
        "- Numbers are integers within the bounds; conditions also in their steps.\n"
        "- A missing key takes its default. Options that do not apply to the variant's stimulus "
        "are ignored.\n"
        "- \"name\", \"description\", \"tags\" and \"author\" are in the language of the "
        "player's request.\n\n"
        "## Scenario\n\n"
        "- \"dpaim\": {0} - code version\n"
        "- \"name\": string, 1-{1} characters\n"
        "- \"version\": integer from 1 (default 1) - the scenario's own version\n"
        "- \"difficulty\": {2} (default none)\n"
        "- \"description\": string up to {3} characters - what the scenario trains and how to "
        "play it\n"
        "- \"tags\": list of up to {4} strings, each up to {5} characters\n"
        "- \"author\": string up to {6} characters\n"
        "- \"stages\": list of 1-{7} stages, played in order\n\n"
        "## Stage\n\n"
        "- \"variants\": list of 1-{8} variants (measurement options, below); each time the "
        "stage starts, one variant is picked at random\n"
        "- \"pass\": transition condition, optional: \"accuracy\" - accuracy at least, % (0 - "
        "none, or {9}..{10} in steps of {9}); \"reaction_ms\" - median net reaction at most, ms "
        "(0 - none, or {11}..{12} in steps of {13}); \"hold\" - aim hold at least, % (0 - none, "
        "or {14}..{15} in steps of {14}; strafe only). Hover has no accuracy, strafe has no "
        "reaction. If the condition is not met, the stage is played again\n"
        "- \"attempts\": integer {16}..{17} (default {18}) - tries when the condition is not "
        "met; after the last one the scenario ends\n"
        "- \"ramp\": \"make harder\" rule, optional: \"option\" ({19}), \"easy\" and \"hard\" - "
        "the option's value on the easiest and the hardest step (different), \"steps\" - "
        "integer {20}..{21} (default {22}). The player starts at step 1, goes one step harder "
        "after {23} successes in a row and one step easier after a failure; success is the "
        "stage's condition (without one: accuracy at least {24} %, strafe: hold at least "
        "{25} %, otherwise median reaction at most 400 ms). Values of \"easy\" and \"hard\":\n",
        kCodeVersion, kMaxScenarioName, joined(levels, " | "), kMaxDescription, kMaxTags,
        kMaxTagChars, kMaxAuthor, kMaxStages, kMaxVariants, kPassAccuracyStep, kMaxPassAccuracy,
        kMinPassReactionMs, kMaxPassReactionMs, kPassReactionStepMs, kPassHoldStep, kMaxPassHold,
        kMinAttempts, kMaxAttempts, kDefaultAttempts, joined(ramps, " | "), kMinAdaptSteps,
        kMaxAdaptSteps, kDefaultAdaptSteps, kAdaptSuccessesUp, kAdaptAccuracy, kAdaptHold);
    for (int i = 0; i < kAdaptOptions; ++i)
        out += ramp_line(static_cast<AdaptOption>(i));
    out += "\n## Variant: measurement options\n\n";
    for (const OptionSpec& s : option_specs())
        out += option_line(s);
    out += "\n## Examples\n\n" + examples();
    return out;
}

}  // namespace aim::core
