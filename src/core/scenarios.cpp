#include "core/scenarios.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <utility>

#include "core/catalog.h"
#include "core/lang.h"

namespace aim::core {

namespace {

// Начало знака UTF-8: не байт продолжения 10xxxxxx.
bool starts_char(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) != 0x80U;
}

// Метка для сравнения: латиница — строчными; та же метка — повтор.
std::string folded(std::string_view tag) {
    std::string out(tag);
    for (char& ch : out)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return out;
}

}  // namespace

std::string_view difficulty_word(Difficulty d) {
    switch (d) {
        case Difficulty::Easy: return "easy";
        case Difficulty::Medium: return "medium";
        case Difficulty::Hard: return "hard";
        case Difficulty::Expert: return "expert";
        case Difficulty::None: break;
    }
    return "none";
}

std::optional<Difficulty> parse_difficulty(std::string_view word) {
    for (int i = 0; i < kDifficulties; ++i) {
        const auto d = static_cast<Difficulty>(i);
        if (difficulty_word(d) == word) return d;
    }
    return std::nullopt;
}

std::string_view difficulty_name(Difficulty d) {
    switch (d) {
        case Difficulty::Easy: return tr("лёгкая");
        case Difficulty::Medium: return tr("средняя");
        case Difficulty::Hard: return tr("трудная");
        case Difficulty::Expert: return tr("эксперт");
        case Difficulty::None: break;
    }
    return tr("не задана");
}

Difficulty next_difficulty(Difficulty d) {
    return static_cast<Difficulty>((static_cast<int>(d) + 1) % kDifficulties);
}

Difficulty builtin_difficulty(int preset) {
    // По порядку kPresets: цвет, классика, две кнопки, слежение, флик,
    // выглядывание, дальность, звук, два прохода, префайр, перебежка,
    // волна, сбоку и сзади, стрейф, вертикаль (D-103).
    constexpr std::array<Difficulty, kPresetCount> kDefault{
        Difficulty::Easy, Difficulty::Easy,   Difficulty::Medium, Difficulty::Medium,
        Difficulty::Hard, Difficulty::Medium, Difficulty::Hard,   Difficulty::Easy,
        Difficulty::Hard, Difficulty::Medium, Difficulty::Expert, Difficulty::Hard,
        Difficulty::Hard, Difficulty::Medium, Difficulty::Medium};
    if (preset < 0 || preset >= kPresetCount) return Difficulty::None;
    return kDefault.at(static_cast<std::size_t>(preset));
}

std::vector<std::string> parse_tags(std::string_view text) {
    // Повтор — та же метка без учёта регистра латиницы.
    std::vector<std::string> tags;
    std::size_t from = 0;
    while (from <= text.size() && std::cmp_less(tags.size(), kMaxTags)) {
        const std::size_t comma = std::min(text.find(',', from), text.size());
        std::string tag = clean_text(text.substr(from, comma - from), kMaxTagChars);
        from = comma + 1;
        if (tag.empty()) continue;
        if (std::ranges::any_of(tags,
                                [&](const std::string& t) { return folded(t) == folded(tag); }))
            continue;
        tags.push_back(std::move(tag));
    }
    return tags;
}

std::string tags_text(const std::vector<std::string>& tags) {
    std::string out;
    for (const std::string& t : tags)
        out += (out.empty() ? "" : ", ") + t;
    return out;
}

std::vector<ListFilter> list_filters(const std::vector<Scenario>& list) {
    std::vector<ListFilter> out{ListFilter{}};
    for (int i = 1; i < kDifficulties; ++i) {
        const auto d = static_cast<Difficulty>(i);
        if (std::ranges::any_of(list, [&](const Scenario& s) { return s.about.difficulty == d; }))
            out.push_back({.kind = ListFilter::Kind::Difficulty, .difficulty = d, .tag = {}});
    }
    for (const Scenario& s : list) {
        for (const std::string& tag : s.about.tags) {
            const bool seen = std::ranges::any_of(out, [&](const ListFilter& f) {
                return f.kind == ListFilter::Kind::Tag && folded(f.tag) == folded(tag);
            });
            if (!seen)
                out.push_back(
                    {.kind = ListFilter::Kind::Tag, .difficulty = Difficulty::None, .tag = tag});
        }
    }
    return out;
}

bool fits_filter(const Scenario& s, const ListFilter& filter) {
    switch (filter.kind) {
        case ListFilter::Kind::All: return true;
        case ListFilter::Kind::Difficulty: return s.about.difficulty == filter.difficulty;
        case ListFilter::Kind::Tag:
            return std::ranges::any_of(s.about.tags, [&](const std::string& t) {
                return folded(t) == folded(filter.tag);
            });
    }
    return true;
}

ListFilter live_filter(const std::vector<Scenario>& list, const ListFilter& filter) {
    const std::vector<ListFilter> all = list_filters(list);
    const auto at = std::ranges::find_if(all, [&](const ListFilter& f) {
        return f.kind == filter.kind && f.difficulty == filter.difficulty &&
               folded(f.tag) == folded(filter.tag);
    });
    return at == all.end() ? ListFilter{} : *at;
}

ListFilter next_filter(const std::vector<Scenario>& list, const ListFilter& filter) {
    const std::vector<ListFilter> all = list_filters(list);
    const ListFilter now = live_filter(list, filter);
    const auto at = std::ranges::find(all, now);
    const auto next = static_cast<std::size_t>(at - all.begin()) + 1;
    return next < all.size() ? all.at(next) : all.front();
}

int reset_out_of_range(ScenarioAbout& about) {
    int reset = 0;
    const auto fix = [&](std::string& field, std::string fixed) {
        if (field == fixed) return;
        field = std::move(fixed);
        ++reset;
    };
    fix(about.description, clean_text(about.description, kMaxDescription));
    fix(about.author, clean_text(about.author, kMaxAuthor));
    std::vector<std::string> tags = parse_tags(tags_text(about.tags));
    if (tags != about.tags) {
        about.tags = std::move(tags);
        ++reset;
    }
    if (about.version < 1) {
        about.version = 1;
        ++reset;
    }
    return reset;
}

bool accuracy_applies(const MeasureOptions& options) {
    // Наведение — только у цели: у прочих стимулов normalized его снимает;
    // у стрейфа (D-103) выстрелов нет.
    const MeasureOptions o = normalized(options);
    return o.action != Action::Hover && o.strafe == Strafe::None;
}

bool reaction_applies(const MeasureOptions& options) {
    return normalized(options).strafe == Strafe::None;
}

bool hold_applies(const MeasureOptions& options) {
    return normalized(options).strafe != Strafe::None;
}

bool judged(const Stage& stage, const MeasureOptions& options) {
    return (stage.pass_accuracy > 0 && accuracy_applies(options)) ||
           (stage.pass_reaction_ms > 0 && reaction_applies(options)) ||
           (stage.pass_hold > 0 && hold_applies(options));
}

bool has_condition(const Stage& stage) {
    return std::ranges::any_of(stage.variants,
                               [&](const MeasureOptions& v) { return judged(stage, v); });
}

void set_default_condition(Stage& stage) {
    if (has_condition(stage)) return;
    if (std::ranges::any_of(stage.variants, accuracy_applies))
        stage.pass_accuracy = kAdaptAccuracy;
    else if (std::ranges::any_of(stage.variants, hold_applies))
        stage.pass_hold = kAdaptHold;
    else
        stage.pass_reaction_ms = kAdaptReactionMs;
}

Stage normalized_stage(const Stage& stage) {
    Stage out = stage;
    for (MeasureOptions& v : out.variants)
        v = normalized(v);
    if (!std::ranges::any_of(out.variants, accuracy_applies)) out.pass_accuracy = 0;
    if (!std::ranges::any_of(out.variants, reaction_applies)) out.pass_reaction_ms = 0;
    if (!std::ranges::any_of(out.variants, hold_applies)) out.pass_hold = 0;
    if (!has_condition(out)) out.attempts = kDefaultAttempts;
    return out;
}

int reset_out_of_range(Stage& stage) {
    int reset = 0;
    if (stage.variants.empty()) {
        stage.variants.emplace_back();
        ++reset;
    }
    if (std::cmp_greater(stage.variants.size(), kMaxVariants)) {
        stage.variants.resize(kMaxVariants);
        ++reset;
    }
    for (MeasureOptions& v : stage.variants)
        reset += reset_out_of_range(v);
    if (stage.pass_accuracy < 0 || stage.pass_accuracy > kMaxPassAccuracy ||
        stage.pass_accuracy % kPassAccuracyStep != 0) {
        stage.pass_accuracy = 0;
        ++reset;
    }
    if (stage.pass_reaction_ms != 0 && (stage.pass_reaction_ms < kMinPassReactionMs ||
                                        stage.pass_reaction_ms > kMaxPassReactionMs ||
                                        stage.pass_reaction_ms % kPassReactionStepMs != 0)) {
        stage.pass_reaction_ms = 0;
        ++reset;
    }
    if (stage.pass_hold < 0 || stage.pass_hold > kMaxPassHold ||
        stage.pass_hold % kPassHoldStep != 0) {
        stage.pass_hold = 0;
        ++reset;
    }
    if (stage.attempts < kMinAttempts || stage.attempts > kMaxAttempts) {
        stage.attempts = kDefaultAttempts;
        ++reset;
    }
    reset += reset_out_of_range(stage.adapt);
    return reset;
}

bool has_adaptation(std::span<const Stage> stages) {
    return std::ranges::any_of(stages, [](const Stage& s) { return s.adapt.active(); });
}

AdaptState adapt_state(const Scenario& s, int stage) {
    AdaptState state;
    if (stage >= 0 && std::cmp_less(stage, s.adapt.size()))
        state = s.adapt.at(static_cast<std::size_t>(stage));
    if (stage >= 0 && std::cmp_less(stage, s.stages.size()))
        adapt_sync(state, s.stages.at(static_cast<std::size_t>(stage)).adapt);
    return state;
}

void set_adapt_state(Scenario& s, int stage, AdaptState state) {
    if (stage < 0 || stage >= kMaxStages) return;
    if (std::cmp_greater_equal(stage, s.adapt.size()))
        s.adapt.resize(static_cast<std::size_t>(stage) + 1);
    s.adapt.at(static_cast<std::size_t>(stage)) = std::move(state);
}

Stage stage_of(const MeasureOptions& options) {
    Stage s;
    s.variants.front() = options;
    return s;
}

void step_stage(Stage& stage, StageRow row, int delta) {
    switch (row) {
        case StageRow::Accuracy:
            stage.pass_accuracy =
                std::clamp(stage.pass_accuracy + delta * kPassAccuracyStep, 0, kMaxPassAccuracy);
            return;
        case StageRow::Reaction: {
            int& ms = stage.pass_reaction_ms;
            if (ms == 0) {
                if (delta > 0) ms = kDefaultPassReactionMs;
                return;
            }
            const int next = ms + delta * kPassReactionStepMs;
            ms = next < kMinPassReactionMs ? 0 : std::min(next, kMaxPassReactionMs);
            return;
        }
        case StageRow::Hold:
            stage.pass_hold = std::clamp(stage.pass_hold + delta * kPassHoldStep, 0, kMaxPassHold);
            return;
        case StageRow::Attempts:
            stage.attempts = std::clamp(stage.attempts + delta, kMinAttempts, kMaxAttempts);
            return;
        case StageRow::AdaptEasy: step_adapt_end(stage.adapt, false, delta); return;
        case StageRow::AdaptHard: step_adapt_end(stage.adapt, true, delta); return;
        case StageRow::AdaptSteps: step_adapt_steps(stage.adapt, delta); return;
        case StageRow::Adapt:
        case StageRow::Move:
        case StageRow::DeleteStage:
        case StageRow::DeleteVariant: return;
    }
}

std::string_view stage_label(StageRow row) {
    switch (row) {
        case StageRow::Accuracy: return tr("Точность не ниже");
        case StageRow::Reaction: return tr("Медиана реакции не выше");
        case StageRow::Hold: return tr("Удержание не ниже");
        case StageRow::Attempts: return tr("Попыток, если условие не выполнено");
        case StageRow::Adapt: return tr("Усложнять");
        case StageRow::AdaptEasy: return tr("Лёгкая ступень");
        case StageRow::AdaptHard: return tr("Трудная ступень");
        case StageRow::AdaptSteps: return tr("Ступеней");
        case StageRow::Move:
        case StageRow::DeleteStage:
        case StageRow::DeleteVariant: break;
    }
    return {};
}

std::string stage_value(const Stage& stage, const MeasureOptions& shown, StageRow row) {
    const Adaptation& adapt = stage.adapt;
    // Края «Усложнять» — словами конструктора у варианта shown.
    const auto end_value = [&](int step) {
        if (!adapt.option) return std::string("—");
        return option_value(at_step(shown, adapt, step), adapt_row(*adapt.option));
    };
    switch (row) {
        case StageRow::Accuracy:
            return stage.pass_accuracy > 0 ? trf("{} %", stage.pass_accuracy)
                                           : std::string(tr("нет"));
        case StageRow::Reaction:
            return stage.pass_reaction_ms > 0 ? trf("{} мс", stage.pass_reaction_ms)
                                              : std::string(tr("нет"));
        case StageRow::Hold:
            return stage.pass_hold > 0 ? trf("{} %", stage.pass_hold) : std::string(tr("нет"));
        case StageRow::Attempts: return std::to_string(stage.attempts);
        case StageRow::Adapt:
            return adapt.option ? std::string(option_label(shown, adapt_row(*adapt.option)))
                                : std::string(tr("нет"));
        case StageRow::AdaptEasy: return end_value(1);
        case StageRow::AdaptHard: return end_value(adapt.steps);
        case StageRow::AdaptSteps:
            return adapt.active() ? std::to_string(adapt.steps) : std::string("—");
        case StageRow::Move:
        case StageRow::DeleteStage:
        case StageRow::DeleteVariant: break;
    }
    return {};
}

void set_adaptation(Stage& stage, std::optional<AdaptOption> option, const MeasureOptions& shown) {
    if (!option || !adapt_applies(*option, shown)) {
        stage.adapt = {};
        return;
    }
    stage.adapt = default_adaptation(*option, shown);
    set_default_condition(stage);
}

void cycle_adaptation(Stage& stage, const MeasureOptions& shown) {
    const int from = stage.adapt.option ? static_cast<int>(*stage.adapt.option) + 1 : 0;
    for (int i = from; i < kAdaptOptions; ++i) {
        const auto o = static_cast<AdaptOption>(i);
        if (!adapt_applies(o, shown)) continue;
        set_adaptation(stage, o, shown);
        return;
    }
    stage.adapt = {};
}

bool composite(std::span<const Stage> stages) {
    return stages.size() > 1 || std::ranges::any_of(stages, [](const Stage& s) {
               return s.variants.size() > 1 || has_condition(s) || s.adapt.active();
           });
}

const MeasureOptions& main_options(const Scenario& s) {
    static const MeasureOptions kNone;
    if (s.stages.empty() || s.stages.front().variants.empty()) return kNone;
    return s.stages.front().variants.front();
}

MeasureOptions& main_options(Scenario& s) {
    if (s.stages.empty()) s.stages.emplace_back();
    if (s.stages.front().variants.empty()) s.stages.front().variants.emplace_back();
    return s.stages.front().variants.front();
}

namespace {

// Наборы варианта v этапа: сам вариант и, у правила «Усложнять», он на
// каждой ступени (D-100).
std::vector<MeasureOptions> variant_sets(const Stage& stage, const MeasureOptions& v) {
    std::vector<MeasureOptions> out{v};
    if (stage.adapt.active())
        for (int step = 1; step <= stage.adapt.steps; ++step)
            out.push_back(at_step(v, stage.adapt, step));
    return out;
}

// Набор в список без повторов по ключу.
void add_set(std::vector<MeasureOptions>& sets, std::vector<std::string>& keys,
             const MeasureOptions& set) {
    std::string key = options_key(set);
    if (std::ranges::find(keys, key) != keys.end()) return;
    keys.push_back(std::move(key));
    sets.push_back(set);
}

}  // namespace

std::vector<MeasureOptions> scenario_sets(const Scenario& s) {
    std::vector<MeasureOptions> sets;
    std::vector<std::string> keys;
    for (std::size_t i = 0; i < s.stages.size(); ++i) {
        const Stage& stage = s.stages[i];
        const int step = adapt_state(s, static_cast<int>(i)).step;
        for (const MeasureOptions& v : stage.variants)
            add_set(sets, keys, at_step(v, stage.adapt, step));
    }
    return sets;
}

std::vector<MeasureOptions> played_sets(const Scenario& s) {
    std::vector<MeasureOptions> sets;
    std::vector<std::string> keys;
    for (const Stage& stage : s.stages)
        for (const MeasureOptions& v : stage.variants)
            for (const MeasureOptions& set : variant_sets(stage, v))
                add_set(sets, keys, set);
    return sets;
}

bool plays_set(const Scenario& s, const MeasureOptions& options) {
    return set_place(s, options).has_value();
}

std::optional<SetPlace> set_place(const Scenario& s, const MeasureOptions& options) {
    const std::string key = options_key(options);
    for (std::size_t i = 0; i < s.stages.size(); ++i) {
        const Stage& stage = s.stages[i];
        for (std::size_t j = 0; j < stage.variants.size(); ++j)
            for (const MeasureOptions& set : variant_sets(stage, stage.variants[j]))
                if (options_key(set) == key)
                    return SetPlace{.stage = static_cast<int>(i), .variant = static_cast<int>(j)};
    }
    return std::nullopt;
}

Scenario builtin_scenario(int index, const PresetSettings& settings) {
    const int i = std::clamp(index, 0, kPresetCount - 1);
    Scenario s{.name = std::string(kPresets.at(static_cast<std::size_t>(i)).name),
               .stages = {stage_of(preset_options(i, settings))},
               .builtin = i,
               .adapt = {},
               .about = {}};
    s.about.difficulty = builtin_difficulty(i);
    return s;
}

std::vector<Scenario> builtin_scenarios(const PresetSettings& settings) {
    std::vector<Scenario> list;
    list.reserve(kPresetCount);
    for (int i = 0; i < kPresetCount; ++i)
        list.push_back(builtin_scenario(i, settings));
    number_scenarios(list);
    return list;
}

void number_scenarios(std::vector<Scenario>& list) {
    int next = 0;
    for (const Scenario& s : list)
        next = std::max(next, s.id);
    for (std::size_t i = 0; i < list.size(); ++i) {
        Scenario& s = list[i];
        const bool repeated =
            std::any_of(list.begin(), list.begin() + static_cast<std::ptrdiff_t>(i),
                        [&](const Scenario& o) { return o.id == s.id; });
        if (s.id <= 0 || repeated) s.id = ++next;
    }
}

int missing_builtins(const std::vector<Scenario>& list) {
    int missing = 0;
    for (int i = 0; i < kPresetCount; ++i)
        if (std::ranges::none_of(list, [i](const Scenario& s) { return s.builtin == i; }))
            ++missing;
    return missing;
}

std::string scenario_title(const Scenario& s) {
    // Имя встроенного и программы каталога (D-105) — на языке интерфейса.
    bool catalog_entry = false;
    for (int i = 0; i < kCatalogSize && !catalog_entry; ++i)
        catalog_entry = catalog_name(i) == s.name;
    if (catalog_entry || s.name == kCustomScenarioName) return std::string(tr(s.name));
    return s.name;
}

std::string scenario_description(const Scenario& s) {
    if (composite(s.stages)) {
        // Этапы по видам: «Классика → Реакция на цвет / Выглядывание».
        std::string chain;
        for (const Stage& stage : s.stages) {
            if (!chain.empty()) chain += " → ";
            std::vector<int> kinds;
            for (const MeasureOptions& v : stage.variants) {
                const int kind = preset_like(v);
                if (std::ranges::find(kinds, kind) != kinds.end()) continue;
                if (!kinds.empty()) chain += " / ";
                chain += tr(kPresets.at(static_cast<std::size_t>(kind)).name);
                kinds.push_back(kind);
            }
        }
        return trf("Этапов: {}. {}.", s.stages.size(), chain);
    }
    const MeasureOptions& o = main_options(s);
    if (s.builtin && preset_index(o) == s.builtin)
        return std::string(tr(kPresets.at(static_cast<std::size_t>(*s.builtin)).description));
    return trf("Свои опции: {}.", describe_short(o));
}

std::string run_title(const std::vector<Scenario>& list, const MeasureOptions& options) {
    for (const Scenario& s : list)
        if (plays_set(s, options)) return scenario_title(s);
    return std::string(tr(kCustomScenarioName));
}

std::string append_text(std::string_view field, std::string_view text, int max_chars) {
    std::string out(field);
    int chars = utf8_length(out);
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (u < 0x20U || u == 0x7FU) continue;
        if (starts_char(c) && ++chars > max_chars) break;
        out += c;
    }
    return out;
}

std::string append_name(std::string_view name, std::string_view text) {
    return append_text(name, text, kMaxScenarioName);
}

std::string clean_name(std::string_view name) {
    return clean_text(name, kMaxScenarioName);
}

std::string clean_text(std::string_view text, int max_chars) {
    // Пробелы слева — не в счёт знаков: иначе метка «, x…» после записи
    // через запятую (tags_text) теряла бы последний знак.
    const std::string all = append_text({}, text, utf8_length(text));
    const std::size_t first = all.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    const std::string out = append_text({}, std::string_view(all).substr(first), max_chars);
    return out.substr(0, out.find_last_not_of(' ') + 1);
}

std::string unique_name(const std::vector<Scenario>& list, std::string_view base, int skip) {
    const auto taken = [&](std::string_view name) {
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            const Scenario& s = list.at(static_cast<std::size_t>(i));
            if (i != skip && (s.name == name || scenario_title(s) == name)) return true;
        }
        return false;
    };
    if (!taken(base)) return std::string(base);
    for (int n = 2;; ++n) {
        std::string name = std::format("{} {}", base, n);
        if (!taken(name)) return name;
    }
}

int utf8_length(std::string_view s) {
    return static_cast<int>(std::ranges::count_if(s, starts_char));
}

std::string drop_last_char(std::string_view s) {
    std::size_t end = s.size();
    while (end > 0) {
        --end;
        if (starts_char(s[end])) break;
    }
    return std::string(s.substr(0, end));
}

}  // namespace aim::core
