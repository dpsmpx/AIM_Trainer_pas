#pragma once

// Профиль игрока в памяти: настройки, свои и предустановленные сценарии,
// закреплённые на главном экране и выбранный, достижения и история
// замеров (D-37, D-38, D-65, D-109). Рекорды и средние выводятся из
// истории (core/records.h). Текст файла профиля — core/profile_file.h,
// истории — core/runs.h.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.h"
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

/// Закреплённые нового профиля (D-109): «Реакция на цвет», «Классика»,
/// «Выглядывание».
std::vector<int> default_pinned();

struct Profile {
    Settings settings;
    /// Свои сценарии игрока по порядку (D-65, D-109): номера с 1; новый
    /// профиль — без них.
    std::vector<Scenario> scenarios;
    /// Наибольший занятый номер в текущей сессии, включая каталоги без сценария.
    /// Не сериализуется: при открытии профиля восстанавливается по каталогам.
    int scenario_id_floor = 0;
    /// Предустановленные — все записи каталога (D-109), номера
    /// preset_id; в профиле от них — только «Хранить последних» и ступени.
    std::vector<Scenario> presets = preset_scenarios();
    /// Закреплённые на главном экране — номера по порядку игрока.
    std::vector<int> pinned = default_pinned();
    int selected = 1;  ///< выбранный закреплённый; закреплённых нет — 0
    bool tutorial_seen = false;
    std::array<bool, kAchievementCount> achievements{};
    std::vector<RunRecord> runs;  ///< история замеров, по порядку
    /// Сессии замера здоровья (D-88, D-96), по порядку файла здоровья.
    std::vector<HealthSession> health;
    /// Итоги составных сценариев (D-97), по порядку файла итогов.
    std::vector<ScenarioTotal> scenario_runs;
};

/// Сценарий с номером id — свой или предустановленный; нет — nullptr.
const Scenario* find_scenario(const Profile& profile, int id);
Scenario* find_scenario(Profile& profile, int id);
/// Все сценарии без копий — предустановленные, затем свои (D-109): где
/// искать сценарий набора параметров (run_title, реплеи рекорда).
std::vector<const Scenario*> every_scenario(const Profile& profile);
/// Имя для замера с опциями options: первого сценария (every_scenario),
/// который его играет (plays_set, D-97); не нашёлся — «Свой сценарий».
std::string run_title(const Profile& profile, const MeasureOptions& options);
/// Закреплённые по порядку — сами сценарии; номер без сценария
/// пропускается.
std::vector<Scenario> pinned_scenarios(const Profile& profile);
/// Закрепить сценарий id в конец (уже закреплён или нет такого —
/// ничего), открепить, сдвинуть на delta мест; выбранный остаётся тем же
/// сценарием, пока он закреплён.
bool is_pinned(const Profile& profile, int id);
void pin(Profile& profile, int id);
void unpin(Profile& profile, int id);
void move_pinned(Profile& profile, int id, int delta);
/// Имя своего сценария без повтора среди своих и предустановленных (D-65,
/// D-109); имя своего с номером skip — не в счёт.
std::string free_name(const Profile& profile, std::string_view base, int skip = 0);
/// Копия предустановленного записи entry — свой сценарий (D-109): те же
/// этапы и о сценарии, имя без повтора (free_name), новый номер. Список
/// своих полон или записи нет — 0, иначе номер копии.
int copy_preset(Profile& profile, int entry);
/// Выдать номер выше всех занятых (0 — свободного номера нет).
int allocate_scenario_id(Profile& profile);
/// Удалить свой сценарий id: он и открепляется (D-109); выбранный — тот
/// же, удалён он сам — следующий.
void delete_own(Profile& profile, int id);
/// Опции закреплённого index; нет такого — встроенная «Классика».
MeasureOptions pinned_options(const Profile& profile, int index);
/// Опции выбранного закреплённого.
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
