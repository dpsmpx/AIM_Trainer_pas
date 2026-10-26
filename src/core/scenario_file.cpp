#include "core/scenario_file.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <utility>

#include "core/catalog.h"
#include "core/text.h"

namespace aim::core {

std::string write_scenario_file(std::string_view name, std::span<const Stage> stages,
                                const ScenarioAbout& about, std::string_view newline) {
    std::string out;
    const auto line = [&](std::string_view text) {
        out += text;
        out += newline;
    };
    const bool adaptive =
        std::ranges::any_of(stages, [](const Stage& st) { return st.adapt.active(); });
    line(adaptive ? kScenarioVersionLine2 : kScenarioVersionLine);
    line("[scenario]");
    line(std::format("name={}", clean_name(name)));
    ScenarioAbout a = about;
    (void)reset_out_of_range(a);
    line(std::format("version={}", a.version));
    line(std::format("difficulty={}", difficulty_word(a.difficulty)));
    if (!a.description.empty()) line(std::format("description={}", a.description));
    if (!a.tags.empty()) line(std::format("tags={}", tags_text(a.tags)));
    if (!a.author.empty()) line(std::format("author={}", a.author));
    for (std::size_t i = 0; i < stages.size(); ++i) {
        const Stage& s = stages[i];
        line("");
        line(std::format("[stage.{}]", i + 1));
        line(std::format("pass_accuracy={}", s.pass_accuracy));
        line(std::format("pass_reaction_ms={}", s.pass_reaction_ms));
        // Удержание у стрейфа (D-106) — только заданное: файл без него — как прежде.
        if (s.pass_hold > 0) line(std::format("pass_hold={}", s.pass_hold));
        line(std::format("attempts={}", s.attempts));
        if (const std::optional<AdaptOption> o = s.adapt.option) {
            line(std::format("adapt={}", adapt_key(*o)));
            line(std::format("adapt_easy={}", adapt_word(*o, s.adapt.easy)));
            line(std::format("adapt_hard={}", adapt_word(*o, s.adapt.hard)));
            line(std::format("adapt_steps={}", s.adapt.steps));
        }
        for (std::size_t j = 0; j < s.variants.size(); ++j) {
            line("");
            line(std::format("[stage.{}.variant.{}]", i + 1, j + 1));
            write_option_lines(out, "", s.variants[j], newline);
        }
    }
    return out;
}

namespace {

// Раздел файла: где сейчас ключи.
struct Section {
    enum class Kind : std::uint8_t { None, Scenario, Stage, Variant } kind = Kind::None;
    int stage = 0;
    int variant = 0;
};

// Этап по ходу чтения: варианты — по номерам разделов; правило
// «Усложнять» — словами, пока не известна его опция.
struct StageReading {
    Stage stage;
    std::map<int, MeasureOptions> variants;
    std::optional<std::string> adapt;
    std::string adapt_easy;
    std::string adapt_hard;
    std::string adapt_steps;
};

// Правило «Усложнять» этапа n из прочитанных слов; не то — без правила и в
// reset.
void read_adaptation(StageReading& r, int n, std::vector<std::string>& reset) {
    if (!r.adapt) return;
    const std::optional<AdaptOption> o = parse_adapt_key(*r.adapt);
    const std::optional<int> easy = o ? parse_adapt_value(*o, r.adapt_easy) : std::nullopt;
    const std::optional<int> hard = o ? parse_adapt_value(*o, r.adapt_hard) : std::nullopt;
    const std::optional<int> steps = parse_int(r.adapt_steps);
    if (!o || !easy || !hard || !steps) {
        reset.push_back(std::format("stage.{}.adapt", n));
        return;
    }
    r.stage.adapt = {.option = o, .easy = *easy, .hard = *hard, .steps = *steps};
}

// Номер в границах 1…limit из начала rest до точки или конца; rest — за ним.
std::optional<int> take_number(std::string_view& rest, int limit, bool& out_of_range) {
    const std::size_t dot = rest.find('.');
    const std::optional<int> n = parse_int(rest.substr(0, dot));
    rest = dot == std::string_view::npos ? std::string_view{} : rest.substr(dot);
    if (!n) return std::nullopt;
    if (*n < 1 || *n > limit) {
        out_of_range = true;
        return std::nullopt;
    }
    return n;
}

// Раздел из «[…]»: незнакомый — None; номер вне границ — None и в reset.
Section parse_section(std::string_view inner, std::vector<std::string>& reset) {
    if (inner == "scenario") return {.kind = Section::Kind::Scenario};
    constexpr std::string_view kStage = "stage.";
    if (!inner.starts_with(kStage)) return {};
    std::string_view rest = inner.substr(kStage.size());
    bool out_of_range = false;
    const std::optional<int> stage = take_number(rest, kMaxStages, out_of_range);
    if (!stage) {
        if (out_of_range) reset.emplace_back(inner);
        return {};
    }
    if (rest.empty()) return {.kind = Section::Kind::Stage, .stage = *stage};
    constexpr std::string_view kVariant = ".variant.";
    if (!rest.starts_with(kVariant)) return {};
    rest = rest.substr(kVariant.size());
    const std::optional<int> variant = take_number(rest, kMaxVariants, out_of_range);
    if (!variant || !rest.empty()) {
        if (out_of_range) reset.emplace_back(inner);
        return {};
    }
    return {.kind = Section::Kind::Variant, .stage = *stage, .variant = *variant};
}

}  // namespace

ScenarioFile read_scenario_file(std::string_view text) {
    ScenarioFile f;
    const std::vector<std::string_view> lines = split_lines(text);
    if (lines.empty() || (trim(lines.front()) != kScenarioVersionLine &&
                          trim(lines.front()) != kScenarioVersionLine2))
        return f;
    Section section;
    std::map<int, StageReading> stages;
    std::optional<std::string> name;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::string_view raw = trim(lines[i]);
        if (raw.empty() || raw.starts_with('#') || raw.starts_with(';')) continue;
        if (raw.starts_with('[') && raw.ends_with(']')) {
            section = parse_section(raw.substr(1, raw.size() - 2), f.reset);
            // Раздел без ключей — тоже этап и вариант: по умолчанию.
            if (section.kind == Section::Kind::Stage) (void)stages[section.stage];
            if (section.kind == Section::Kind::Variant)
                (void)stages[section.stage].variants[section.variant];
            continue;
        }
        const std::size_t eq = raw.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view key = trim(raw.substr(0, eq));
        const std::string_view value = raw.substr(eq + 1);
        switch (section.kind) {
            case Section::Kind::None: break;
            case Section::Kind::Scenario: {
                ScenarioAbout& a = f.about;
                if (key == "name") name = clean_name(value);
                if (key == "description") a.description = clean_text(value, kMaxDescription);
                if (key == "tags") a.tags = parse_tags(value);
                if (key == "author") a.author = clean_text(value, kMaxAuthor);
                if (key == "difficulty") {
                    const std::optional<Difficulty> d = parse_difficulty(trim(value));
                    f.difficulty_set = d.has_value();
                    a.difficulty = d.value_or(Difficulty::None);
                    if (!d) f.reset.emplace_back("difficulty");
                }
                if (key == "version") {
                    const std::optional<int> v = parse_int(value);
                    a.version = v && *v >= 1 ? *v : 1;
                    if (!v || *v < 1) f.reset.emplace_back("version");
                }
                break;
            }
            case Section::Kind::Stage: {
                StageReading& r = stages[section.stage];
                if (key == "adapt") r.adapt = std::string(value);
                if (key == "adapt_easy") r.adapt_easy = value;
                if (key == "adapt_hard") r.adapt_hard = value;
                if (key == "adapt_steps") r.adapt_steps = value;
                Stage& s = r.stage;
                int* field = key == "pass_accuracy"      ? &s.pass_accuracy
                             : key == "pass_reaction_ms" ? &s.pass_reaction_ms
                             : key == "pass_hold"        ? &s.pass_hold
                             : key == "attempts"         ? &s.attempts
                                                         : nullptr;
                if (field == nullptr) break;
                if (const std::optional<int> v = parse_int(value))
                    *field = *v;
                else
                    f.reset.push_back(std::format("stage.{}.{}", section.stage, key));
                break;
            }
            case Section::Kind::Variant: {
                MeasureOptions& o = stages[section.stage].variants[section.variant];
                if (apply_option(key, value, o) == std::optional<bool>(false))
                    f.reset.push_back(
                        std::format("stage.{}.variant.{}.{}", section.stage, section.variant, key));
                break;
            }
        }
    }
    for (auto& [n, reading] : stages) {
        if (reading.variants.empty()) {
            f.reset.push_back(std::format("stage.{}", n));
            continue;
        }
        read_adaptation(reading, n, f.reset);
        Stage s = std::move(reading.stage);
        s.variants.clear();
        for (auto& [m, options] : reading.variants)
            s.variants.push_back(options);
        if (reset_out_of_range(s) > 0) f.reset.push_back(std::format("stage.{}", n));
        f.stages.push_back(std::move(s));
    }
    if (!name || name->empty()) f.reset.emplace_back("name");
    f.name = name.value_or(std::string{});
    f.ok = !f.stages.empty();
    return f;
}

ScenarioSource settle_scenario(Scenario& s, std::optional<std::string_view> text, bool from_profile,
                               std::vector<std::string>& reset) {
    const auto preset_name = [&] {
        if (s.name.empty() && s.builtin) s.name = std::string(catalog_name(*s.builtin));
    };
    // По умолчанию: встроенный и программа — из каталога (D-105), свой —
    // «Классика».
    const auto defaults = [&] {
        s.stages = s.builtin ? catalog_scenario(*s.builtin).stages : builtin_scenario(1).stages;
        if (!from_profile && !s.builtin) s.name.clear();
        preset_name();
    };
    // Встроенный без записанного о себе — сложность по умолчанию (D-102),
    // программа — всё о ней из каталога (D-105).
    const auto builtin_about = [&] {
        if (!s.builtin || s.about != ScenarioAbout{}) return;
        if (*s.builtin < kPresetCount)
            s.about.difficulty = builtin_difficulty(*s.builtin);
        else
            s.about = catalog_scenario(*s.builtin).about;
    };
    if (text) {
        ScenarioFile f = read_scenario_file(*text);
        if (!f.ok) {
            defaults();
            builtin_about();
            return ScenarioSource::Broken;
        }
        s.name = std::move(f.name);
        s.stages = std::move(f.stages);
        s.about = std::move(f.about);
        // Файл прежней версии без сложности — у встроенного своя (D-102).
        if (!f.difficulty_set && s.builtin) s.about.difficulty = catalog_difficulty(*s.builtin);
        reset = std::move(f.reset);
        preset_name();
        return ScenarioSource::File;
    }
    builtin_about();
    if (from_profile) return ScenarioSource::Profile;
    if (!s.builtin) return ScenarioSource::Missing;
    defaults();
    return ScenarioSource::Builtin;
}

std::string scenario_export_name(int id, const LocalTime& when) {
    return std::format("export_scenario_{}_{:04}{:02}{:02}.ini", id, when.year, when.month,
                       when.day);
}

bool is_scenario_export(std::string_view name) {
    constexpr std::string_view kPrefix = "export_scenario_";
    constexpr std::string_view kExt = ".ini";
    if (!name.starts_with(kPrefix) || !name.ends_with(kExt)) return false;
    const std::string_view middle =
        name.substr(kPrefix.size(), name.size() - kPrefix.size() - kExt.size());
    const std::size_t sep = middle.find('_');
    if (sep == 0 || sep == std::string_view::npos || middle.size() - sep - 1 != 8) return false;
    return std::ranges::all_of(middle.substr(0, sep),
                               [](char ch) { return ch >= '0' && ch <= '9'; }) &&
           std::ranges::all_of(middle.substr(sep + 1),
                               [](char ch) { return ch >= '0' && ch <= '9'; });
}

Scenario imported_scenario(const ScenarioFile& f, const std::vector<Scenario>& list) {
    Scenario s;
    s.stages = f.stages;
    s.about = f.about;
    s.name = unique_name(list, f.name.empty() ? std::string(kCustomScenarioName) : f.name);
    return s;
}

std::string scenario_key(std::span<const Stage> stages) {
    // Каноничный текст: этапы к сути, варианты — по ключу набора (он и есть
    // их суть, D-38), порядок вариантов не в счёт — выбор случайный.
    std::string canon;
    for (const Stage& raw : stages) {
        const Stage s = normalized_stage(raw);
        std::vector<std::string> keys;
        keys.reserve(s.variants.size());
        for (const MeasureOptions& v : s.variants)
            keys.push_back(options_key(v));
        std::ranges::sort(keys);
        canon += std::format("stage;{};{};{}", s.pass_accuracy, s.pass_reaction_ms, s.attempts);
        // Удержание (D-106) — в ключе, только заданное: ключ прежних — прежний.
        if (s.pass_hold > 0) canon += std::format(";hold={}", s.pass_hold);
        // Правило «Усложнять» (D-100) — в ключе; без него ключ прежний.
        if (s.adapt.active()) canon += ";adapt=" + adapt_rule_key(s.adapt);
        for (const std::string& k : keys)
            canon += "|" + k;
        canon += '\n';
    }
    // FNV-1a, 64 бит: короткий ключ для файла итогов.
    std::uint64_t hash = 14'695'981'039'346'656'037ULL;
    for (const char c : canon) {
        hash ^= static_cast<unsigned char>(c);
        hash *= 1'099'511'628'211ULL;
    }
    return std::format("{:016x}", hash);
}

}  // namespace aim::core
