#include "core/profile.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <optional>
#include <utility>

#include "core/lang.h"
#include "core/rules.h"

namespace aim::core {

const std::array<AchievementInfo, kAchievementCount> kAchievements{{
    {"first_run", "Первый замер", "Закончи свой первый замер"},
    {"bullseye", "В яблочко", "Попади почти точно в центр цели"},
    {"lightning", "Молниеносно", "Отреагируй быстрее 150 мс"},
    {"combo100", "Серия x100", "100 попаданий подряд без промаха"},
    {"thousand", "Тысяча", "Набери 1000 очков за один замер"},
    {"sniper", "Снайпер", "Закончи замер (от 20 выстрелов) с точностью 90%+"},
    {"veteran", "Ветеран", "Сделай 1000 замеров"},
    {"two_hands", "Обе руки", "Набери 500+ очков с кнопками по цвету цели"},
}};

namespace {

// Номера достижений — как в kAchievements.
constexpr int kFirstRun = 0;
constexpr int kBullseye = 1;
constexpr int kLightning = 2;
constexpr int kCombo100 = 3;
constexpr int kThousand = 4;
constexpr int kSniper = 5;
constexpr int kVeteran = 6;
constexpr int kTwoHands = 7;

constexpr int kVeteranRuns = 1000;
constexpr int kTwoHandsScore = 500;
constexpr double kSniperAccuracy = 90.0;

int step_average(int value, int delta) {
    // Ближайшая ступень к value, затем delta ступеней.
    const auto& steps = kAverageRunSteps;
    std::size_t nearest = 0;
    for (std::size_t i = 1; i < steps.size(); ++i)
        if (std::abs(steps.at(i) - value) < std::abs(steps.at(nearest) - value)) nearest = i;
    const int index =
        std::clamp(static_cast<int>(nearest) + delta, 0, static_cast<int>(steps.size()) - 1);
    return steps.at(static_cast<std::size_t>(index));
}

}  // namespace

void step_setting(Settings& settings, SettingRow row, int delta) {
    switch (row) {
        case SettingRow::AverageRuns:
            settings.average_runs = step_average(settings.average_runs, delta);
            break;
        case SettingRow::Sensitivity: {
            // Сотые — без накопленной ошибки двоичных дробей.
            const double next = settings.sensitivity + delta * kSensitivityStep;
            settings.sensitivity =
                std::clamp(std::round(next * 100.0) / 100.0, kMinSensitivity, kMaxSensitivity);
            break;
        }
    }
}

void reset_settings(Settings& settings) {
    const Settings defaults;
    settings.average_runs = defaults.average_runs;
    settings.sound = defaults.sound;
    settings.hud = defaults.hud;
    settings.replays = defaults.replays;
}

int reset_out_of_range(Settings& settings) {
    const Settings defaults;
    int reset = 0;
    const auto check = [&](int& value, int low, int high, int fallback) {
        if (value < low || value > high) {
            value = fallback;
            ++reset;
        }
    };
    check(settings.average_runs, kMinAverageRuns, kMaxAverageRuns, defaults.average_runs);
    if (settings.theme.empty()) {
        settings.theme = defaults.theme;
        ++reset;
    }
    check(settings.font, 0, kFontCount - 1, defaults.font);
    check(settings.health_series, 1, kMaxHealthSeries, defaults.health_series);
    if (settings.birth_year != 0)
        check(settings.birth_year, kMinBirthYear, kMaxBirthYear, defaults.birth_year);
    const double sensitivity = settings.sensitivity;
    if (std::isnan(sensitivity) || sensitivity < kMinSensitivity || sensitivity > kMaxSensitivity) {
        settings.sensitivity = defaults.sensitivity;
        ++reset;
    }
    return reset;
}

std::vector<int> default_pinned() {
    // Номера записей каталога: замер на цвет, «Классика», 3D «Выглядывание».
    return {preset_id(0), preset_id(1), preset_id(5)};
}

const Scenario* find_scenario(const Profile& profile, int id) {
    const std::vector<Scenario>& list = id < 0 ? profile.presets : profile.scenarios;
    const auto it = std::ranges::find(list, id, &Scenario::id);
    return it == list.end() ? nullptr : &*it;
}

Scenario* find_scenario(Profile& profile, int id) {
    return const_cast<Scenario*>(find_scenario(std::as_const(profile), id));
}

std::vector<const Scenario*> every_scenario(const Profile& profile) {
    std::vector<const Scenario*> out;
    out.reserve(profile.presets.size() + profile.scenarios.size());
    for (const std::vector<Scenario>* list : {&profile.presets, &profile.scenarios})
        for (const Scenario& s : *list)
            out.push_back(&s);
    return out;
}

std::string run_title(const Profile& profile, const MeasureOptions& options) {
    for (const Scenario* s : every_scenario(profile))
        if (plays_set(*s, options)) return scenario_title(*s);
    return std::string(tr(kCustomScenarioName));
}

std::vector<Scenario> pinned_scenarios(const Profile& profile) {
    std::vector<Scenario> out;
    for (const int id : profile.pinned)
        if (const Scenario* s = find_scenario(profile, id)) out.push_back(*s);
    return out;
}

bool is_pinned(const Profile& profile, int id) {
    return std::ranges::find(profile.pinned, id) != profile.pinned.end();
}

namespace {

// Номер выбранного закреплённого: что бы ни сдвинулось, выбран тот же.
std::optional<int> selected_id(const Profile& profile) {
    if (profile.selected < 0 || std::cmp_greater_equal(profile.selected, profile.pinned.size()))
        return std::nullopt;
    return profile.pinned.at(static_cast<std::size_t>(profile.selected));
}

void reselect(Profile& profile, std::optional<int> id) {
    const auto it = id ? std::ranges::find(profile.pinned, *id) : profile.pinned.end();
    profile.selected = it != profile.pinned.end()
                           ? static_cast<int>(it - profile.pinned.begin())
                           : std::clamp(profile.selected, 0,
                                        std::max(0, static_cast<int>(profile.pinned.size()) - 1));
}

}  // namespace

void pin(Profile& profile, int id) {
    if (is_pinned(profile, id) || find_scenario(profile, id) == nullptr) return;
    const std::optional<int> was = selected_id(profile);
    profile.pinned.push_back(id);
    reselect(profile, was ? was : std::optional<int>(id));
}

void unpin(Profile& profile, int id) {
    const std::optional<int> was = selected_id(profile);
    std::erase(profile.pinned, id);
    reselect(profile, was);
}

void move_pinned(Profile& profile, int id, int delta) {
    const auto it = std::ranges::find(profile.pinned, id);
    if (it == profile.pinned.end()) return;
    const std::optional<int> was = selected_id(profile);
    const auto from = static_cast<int>(it - profile.pinned.begin());
    const int to = std::clamp(from + delta, 0, static_cast<int>(profile.pinned.size()) - 1);
    profile.pinned.erase(it);
    profile.pinned.insert(profile.pinned.begin() + to, id);
    reselect(profile, was);
}

std::string free_name(const Profile& profile, std::string_view base, int skip) {
    std::vector<Scenario> all = profile.presets;
    all.insert(all.end(), profile.scenarios.begin(), profile.scenarios.end());
    const auto it = skip > 0 ? std::ranges::find(all, skip, &Scenario::id) : all.end();
    return unique_name(all, base, it == all.end() ? -1 : static_cast<int>(it - all.begin()));
}

int allocate_scenario_id(Profile& profile) {
    int last = profile.scenario_id_floor;
    for (const Scenario& s : profile.scenarios)
        last = std::max(last, s.id);
    if (last >= kMaxScenarioId) return 0;
    profile.scenario_id_floor = last + 1;
    return profile.scenario_id_floor;
}

int copy_preset(Profile& profile, int entry) {
    const Scenario* preset = find_scenario(profile, preset_id(entry));
    if (preset == nullptr || std::cmp_greater_equal(profile.scenarios.size(), kMaxScenarios))
        return 0;
    Scenario copy = *preset;
    copy.builtin.reset();
    copy.id = allocate_scenario_id(profile);
    if (copy.id == 0) return 0;
    copy.adapt.clear();
    // Имя — на языке интерфейса, без повтора и среди предустановленных.
    copy.name = free_name(profile, scenario_title(*preset));
    profile.scenarios.push_back(std::move(copy));
    return profile.scenarios.back().id;
}

void delete_own(Profile& profile, int id) {
    if (id <= 0) return;
    unpin(profile, id);
    std::erase_if(profile.scenarios, [id](const Scenario& s) { return s.id == id; });
}

MeasureOptions pinned_options(const Profile& profile, int index) {
    if (index >= 0 && std::cmp_less(index, profile.pinned.size()))
        if (const Scenario* s =
                find_scenario(profile, profile.pinned.at(static_cast<std::size_t>(index))))
            return normalized(main_options(*s));
    return normalized(main_options(builtin_scenario(1)));
}

MeasureOptions selected_options(const Profile& profile) {
    return pinned_options(profile, profile.selected);
}

bool unlock(Profile& profile, int achievement) {
    if (achievement < 0 || achievement >= kAchievementCount) return false;
    bool& flag = profile.achievements[static_cast<std::size_t>(achievement)];
    if (flag) return false;
    flag = true;
    return true;
}

std::vector<int> achievements_on_event(Profile& profile, const GameEvent& event,
                                       Stimulus stimulus) {
    std::vector<int> opened;
    if (event.kind != GameEventKind::Hit) return opened;
    const auto try_unlock = [&](int id, bool condition) {
        if (condition && unlock(profile, id)) opened.push_back(id);
    };
    try_unlock(kBullseye, stimulus == Stimulus::Target && event.accuracy >= kPreciseHit);
    // Реакция — главным числом, чистая (D-75).
    try_unlock(kLightning, to_ms(event.net) < kFastReactionMs);
    try_unlock(kCombo100, event.combo >= kComboAchievement);
    try_unlock(kThousand, event.score >= kScoreAchievement);
    return opened;
}

FinishResult finish_game(Profile& profile, const RunRecord& run) {
    FinishResult result;
    const GameSummary& summary = run.summary;
    const ComboStats before =
        combo_stats(profile.runs, summary.options, profile.settings.average_runs);
    result.new_best = counts_for_record(summary) &&
                      (!before.best || better(summary, profile.runs[*before.best].summary));
    profile.runs.push_back(run);
    profile.runs.back().summary.reactions_ms.clear();

    const auto try_unlock = [&](int id, bool condition) {
        if (condition && unlock(profile, id)) result.unlocked.push_back(id);
    };
    const auto runs = static_cast<int>(profile.runs.size());
    try_unlock(kFirstRun, runs >= 1);
    try_unlock(kSniper, summary.shots >= kRecordMinShots && summary.accuracy >= kSniperAccuracy);
    try_unlock(kVeteran, runs >= kVeteranRuns);
    try_unlock(kTwoHands, summary.options.buttons != Buttons::Left &&
                              summary.options.action == Action::Click &&
                              summary.options.stimulus == Stimulus::Target &&
                              summary.score >= kTwoHandsScore);
    return result;
}

}  // namespace aim::core
