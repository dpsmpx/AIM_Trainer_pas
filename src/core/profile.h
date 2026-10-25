#pragma once

// Профиль игрока в памяти: настройки, список сценариев и выбранный,
// достижения и история замеров (D-37, D-38, D-65). Рекорды и средние
// выводятся из истории (core/records.h). Текст файла профиля —
// core/profile_file.h, истории — core/runs.h.

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/game.h"
#include "core/health.h"
#include "core/measure.h"
#include "core/records.h"
#include "core/runs.h"
#include "core/scenario_totals.h"
#include "core/scenarios.h"
#include "core/texture_art.h"

namespace aim::core {

// ---- Настройки ----
/// Общая жизнь цели наборов прежних профилей — до множителя набора (D-21);
/// в настройках её больше нет, она переходит во встроенные сценарии
/// (D-65).
inline constexpr int kMinBaseLifetimeMs = 500;
inline constexpr int kMaxBaseLifetimeMs = 2000;
/// Шрифт (D-43): 0 — DejaVu Sans Condensed, 1 — DejaVu Sans Mono.
inline constexpr int kFontCount = 2;
/// Ступени «Среднее за N».
inline constexpr std::array<int, 8> kAverageRunSteps{5, 10, 20, 30, 50, 100, 200, 500};

struct Settings {
    int average_runs = kDefaultAverageRuns;  ///< N у «среднего за N» (D-38)
    bool sound = true;
    bool menu_effects = true;  ///< частицы фона меню, связи и линии к курсору (D-47)
    /// Тема (D-44): слово встроенной (dark, neon, minimal) или имя файла
    /// themes/ИМЯ.ini игрока.
    std::string theme = "dark";
    int font = 0;         ///< kFontCount: 0 — Condensed (D-43)
    bool hud = true;      ///< панели и надписи в окне замера (D-45)
    bool replays = true;  ///< писать вход замера и реплей рекорда (D-45)
    /// Чувствительность 3D-замера, как в CS2: × 0,022° на отсчёт (D-58).
    double sensitivity = kDefaultSensitivity;
    /// Узоры 3D-сцен (D-104): показ, как тема, — в набор не входит.
    TextureSet textures = TextureSet::Polygon;
    /// «Здоровье» (D-88, D-96): серия замеров — новая по кнопке «Новая
    /// серия»; опрос перед замером; год рождения для справки о возрасте —
    /// 0, не указан.
    int health_series = 1;
    bool health_survey = true;
    int birth_year = 0;
};

/// Номер серии «Здоровья» — не больше; год рождения — в границах.
inline constexpr int kMaxHealthSeries = 9'999;
inline constexpr int kMinBirthYear = 1900;
inline constexpr int kMaxBirthYear = 2100;

/// Ряд панели настроек со ступенями «−»/«+».
enum class SettingRow : std::uint8_t { AverageRuns, Sensitivity };

/// Шаг ряда на delta ступеней с границами.
void step_setting(Settings& settings, SettingRow row, int delta);
/// «Сбросить по умолчанию»: N, звук, интерфейс замера и запись реплеев;
/// тему, шрифт, эффекты и чувствительность не трогает.
void reset_settings(Settings& settings);
/// Значение вне границ — к умолчанию; для настроек, прочитанных из файла.
/// Возвращает, сколько полей сброшено.
int reset_out_of_range(Settings& settings);
/// То же для общих настроек наборов прежнего профиля (D-65).
int reset_out_of_range(PresetSettings& settings);

// ---- Достижения ----
inline constexpr int kAchievementCount = 8;

struct AchievementInfo {
    std::string_view key;  ///< ключ в файле профиля
    std::string_view name;
    std::string_view description;
};

extern const std::array<AchievementInfo, kAchievementCount> kAchievements;

/// Порог серии и счёта для достижений «Серия x100» и «Тысяча».
inline constexpr int kComboAchievement = 100;
inline constexpr int kScoreAchievement = 1000;
/// «Молниеносно» — реакция короче, мс.
inline constexpr double kFastReactionMs = 150.0;

// ---- Профиль ----

struct Profile {
    Settings settings;
    /// Сценарии меню по порядку (D-65); новый профиль — встроенные.
    std::vector<Scenario> scenarios = builtin_scenarios();
    int selected = 1;  ///< выбранный сценарий; список пуст — 0
    bool tutorial_seen = false;
    std::array<bool, kAchievementCount> achievements{};
    std::vector<RunRecord> runs;  ///< история замеров, по порядку
    /// Сессии замера здоровья (D-88, D-96), по порядку файла здоровья.
    std::vector<HealthSession> health;
    /// Итоги составных сценариев (D-97), по порядку файла итогов.
    std::vector<ScenarioTotal> scenario_runs;
};

/// Опции сценария index; нет такого (список пуст) — встроенная «Классика».
MeasureOptions scenario_options(const Profile& profile, int index);
/// Опции выбранного сценария.
MeasureOptions selected_options(const Profile& profile);

/// Открыть достижение; true — открыто сейчас, а не раньше.
bool unlock(Profile& profile, int achievement);

/// Достижения по событию замера со стимулом stimulus: по попаданию — «В
/// яблочко» (только у цели: у 3D точность — голова или тело, а не близость
/// к центру), «Молниеносно», «Серия x100», «Тысяча». Возвращает открытые
/// сейчас.
std::vector<int> achievements_on_event(Profile& profile, const GameEvent& event,
                                       Stimulus stimulus = Stimulus::Target);

struct FinishResult {
    std::vector<int> unlocked;  ///< открытые сейчас достижения
    bool new_best = false;      ///< лучший замер своего набора (D-38)
};

/// Итог законченного замера: в историю, рекорд набора, достижения по итогу.
FinishResult finish_game(Profile& profile, const RunRecord& run);

}  // namespace aim::core
