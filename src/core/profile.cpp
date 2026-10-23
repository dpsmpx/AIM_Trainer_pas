#include "core/profile.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>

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

int reset_out_of_range(PresetSettings& settings) {
    const PresetSettings defaults;
    int reset = 0;
    const auto check = [&](int& value, int low, int high, int fallback) {
        if (value < low || value > high) {
            value = fallback;
            ++reset;
        }
    };
    check(settings.target_size, kMinTargetSize, kMaxTargetSize, defaults.target_size);
    check(settings.lifetime_ms, kMinBaseLifetimeMs, kMaxBaseLifetimeMs, defaults.lifetime_ms);
    check(settings.lives, kMinLives, kMaxLives, defaults.lives);
    return reset;
}

MeasureOptions scenario_options(const Profile& profile, int index) {
    if (index < 0 || index >= static_cast<int>(profile.scenarios.size()))
        return normalized(main_options(builtin_scenario(1)));
    return normalized(main_options(profile.scenarios.at(static_cast<std::size_t>(index))));
}

MeasureOptions selected_options(const Profile& profile) {
    return scenario_options(profile, profile.selected);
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
