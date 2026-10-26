#include "core/scenario_replays.h"

#include <algorithm>
#include <format>
#include <tuple>

#include "core/catalog.h"
#include "core/scenario_file.h"
#include "core/text.h"

namespace aim::core {

namespace {

// Порядок времени: раньше — меньше.
auto time_key(const LocalTime& t) {
    return std::tie(t.year, t.month, t.day, t.hour, t.minute, t.second);
}

// ГГГГММДД-ЧЧММСС → время; иное — пусто.
std::optional<LocalTime> parse_stamp(std::string_view s) {
    if (s.size() != 15 || s[8] != '-') return std::nullopt;
    const auto num = [&](std::size_t at, std::size_t len) { return parse_int(s.substr(at, len)); };
    if (!std::all_of(s.begin(), s.begin() + 8, [](char c) { return c >= '0' && c <= '9'; }) ||
        !std::all_of(s.begin() + 9, s.end(), [](char c) { return c >= '0' && c <= '9'; }))
        return std::nullopt;
    const LocalTime t{.year = num(0, 4).value_or(0),
                      .month = num(4, 2).value_or(0),
                      .day = num(6, 2).value_or(0),
                      .hour = num(9, 2).value_or(0),
                      .minute = num(11, 2).value_or(0),
                      .second = num(13, 2).value_or(0)};
    if (t.month < 1 || t.month > 12 || t.day < 1 || t.day > 31 || t.hour > 23 || t.minute > 59 ||
        t.second > 60)
        return std::nullopt;
    return t;
}

// Реплей замера из имени файла: last_/fav_ + время [+ _N] + .replay.
std::optional<ReplayEntry> parse_run_replay(const std::string& name) {
    constexpr std::string_view kExt = ".replay";
    const std::string_view n = name;
    bool favorite = false;
    std::string_view rest;
    if (n.starts_with("last_")) {
        rest = n.substr(5);
    } else if (n.starts_with("fav_")) {
        favorite = true;
        rest = n.substr(4);
    } else {
        return std::nullopt;
    }
    if (!rest.ends_with(kExt)) return std::nullopt;
    rest.remove_suffix(kExt.size());
    // Второй замер той же секунды — с номером попытки.
    if (rest.size() > 15) {
        if (rest[15] != '_' || !parse_int(rest.substr(16))) return std::nullopt;
        rest = rest.substr(0, 15);
    }
    const std::optional<LocalTime> when = parse_stamp(rest);
    if (!when) return std::nullopt;
    return ReplayEntry{.when = *when, .favorite = favorite, .file = name};
}

}  // namespace

std::string scenarios_folder(int profile) {
    return std::format("{}/profile{}", kScenarioFolder, profile);
}

namespace {

constexpr std::string_view kPresetFolder = "preset_";

}  // namespace

std::string scenario_folder(int profile, int id) {
    if (const std::optional<int> entry = preset_entry(id))
        return std::format("{}/{}{}", scenarios_folder(profile), kPresetFolder,
                           catalog_word(*entry));
    return std::format("{}/{}", scenarios_folder(profile), id);
}

std::optional<int> parse_scenario_folder(std::string_view name) {
    if (name.starts_with(kPresetFolder)) {
        const std::optional<int> entry = parse_catalog_word(name.substr(kPresetFolder.size()));
        return entry ? std::optional<int>(preset_id(*entry)) : std::nullopt;
    }
    const std::optional<int> id = parse_int(name);
    return id && *id > 0 ? id : std::nullopt;
}

std::string record_replay_name(const MeasureOptions& options) {
    std::string key = options_key(options);
    std::ranges::replace(key, ';', '_');
    return std::format("record_{}.replay", key);
}

bool is_scenario_file(std::string_view name) {
    return name == kScenarioFileName || name == kScenarioBackupName ||
           (name.starts_with("record_") && name.ends_with(".replay")) ||
           parse_run_replay(std::string(name)).has_value();
}

std::string run_replay_name(bool favorite, const LocalTime& when, int attempt) {
    std::string name =
        std::format("{}_{:04}{:02}{:02}-{:02}{:02}{:02}", favorite ? "fav" : "last", when.year,
                    when.month, when.day, when.hour, when.minute, when.second);
    if (attempt > 1) name += std::format("_{}", attempt);
    return name + ".replay";
}

const ReplayEntry* ScenarioReplays::find(const LocalTime& when) const {
    const auto it =
        std::ranges::find_if(runs, [&](const ReplayEntry& e) { return e.when == when; });
    return it == runs.end() ? nullptr : &*it;
}

int ScenarioReplays::favorites() const {
    return static_cast<int>(std::ranges::count_if(runs, &ReplayEntry::favorite));
}

bool ScenarioReplays::has_record(const MeasureOptions& options) const {
    return std::ranges::find(records, record_replay_name(options)) != records.end();
}

int ScenarioReplays::total() const {
    return static_cast<int>(runs.size() + records.size());
}

ScenarioReplays scenario_replays(const std::vector<std::string>& files) {
    ScenarioReplays out;
    for (const std::string& name : files) {
        if (name.starts_with("record_") && name.ends_with(".replay")) {
            out.records.push_back(name);
        } else if (std::optional<ReplayEntry> e = parse_run_replay(name)) {
            out.runs.push_back(std::move(*e));
        }
    }
    // Свежие первыми; одна секунда — по имени (попытка 2 — после 1).
    std::ranges::sort(out.runs, [](const ReplayEntry& a, const ReplayEntry& b) {
        if (a.when != b.when) return time_key(a.when) > time_key(b.when);
        return a.file < b.file;
    });
    return out;
}

std::vector<std::string> evicted_last(const ScenarioReplays& replays, int keep) {
    std::vector<std::string> out;
    int kept = 0;
    for (const ReplayEntry& e : replays.runs) {
        if (e.favorite) continue;
        if (kept < std::max(keep, 0))
            ++kept;
        else
            out.push_back(e.file);
    }
    return out;
}

std::vector<std::size_t> favorite_runs(const std::vector<RunRecord>& runs,
                                       const ScenarioReplays& replays) {
    std::vector<std::size_t> out;
    for (std::size_t i = runs.size(); i-- > 0;) {
        const ReplayEntry* e = replays.find(runs[i].when);
        if (e != nullptr && e->favorite) out.push_back(i);
    }
    return out;
}

}  // namespace aim::core
