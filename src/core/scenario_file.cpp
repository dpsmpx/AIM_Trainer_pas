#include "core/scenario_file.h"

#include <algorithm>
#include <cstdint>
#include <format>
#include <optional>
#include <utility>

namespace aim::core {

ScenarioSource settle_scenario(Scenario& s, std::optional<std::string_view> text,
                               std::vector<std::string>& reset) {
    if (!text) return ScenarioSource::Missing;
    ScenarioCode f = read_scenario_code(*text, CodeMode::Lenient);
    if (!f.ok) {
        // Не прочитан — «Классика» без имени: его даёт список.
        s.stages = builtin_scenario(1).stages;
        s.name.clear();
        s.about = {};
        return ScenarioSource::Broken;
    }
    s.name = std::move(f.name);
    s.stages = std::move(f.stages);
    s.about = std::move(f.about);
    reset = std::move(f.reset);
    return ScenarioSource::File;
}

std::string scenario_export_name(int id, const LocalTime& when) {
    return std::format("export_scenario_{}_{:04}{:02}{:02}.dpaim", id, when.year, when.month,
                       when.day);
}

bool is_scenario_export(std::string_view name) {
    constexpr std::string_view kPrefix = "export_scenario_";
    constexpr std::string_view kExt = ".dpaim";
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

Scenario imported_scenario(const ScenarioCode& c, const std::vector<Scenario>& list) {
    Scenario s;
    s.stages = c.stages;
    s.about = c.about;
    s.name = unique_name(list, c.name.empty() ? std::string(kCustomScenarioName) : c.name);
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
