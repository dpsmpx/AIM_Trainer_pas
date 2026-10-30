#pragma once

// Файлы игрока — свой формат с версией (D-38): профиль profileN.ini
// (настройки, список сценариев — номера и порядок, D-97, — выбранный,
// достижения), история profileN_runs.csv
// (core/runs.h), aim_trainer.ini папки по умолчанию (последний профиль и
// папка сохранений, D-30, D-33). Только текст: чтение и запись файлов —
// платформа и программа.
//
// Профиль — строки «ключ=значение», первой — версия формата. Неизвестные
// ключи пропускаются; значение вне смысла или границ — поле по умолчанию, и
// это видно игроку.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/ai_agent.h"
#include "core/dock.h"
#include "core/hardware.h"
#include "core/lang.h"
#include "core/profile.h"
#include "core/runs.h"
#include "core/window_state.h"

namespace aim::core {

/// Профилей — 4, номера 1…4.
inline constexpr int kProfileCount = 4;

inline constexpr std::string_view kProfileVersionLine = "# DP AIM Trainer profile v2";

std::string profile_file_name(int profile);
std::string runs_file_name(int profile);
std::string corrupt_backup_file_name(int profile);
/// Копия файла игрока другой версии (D-108): profileN_X → profileN_old_X.
std::string old_file_name(std::string_view name);
/// Файл текущей версии (D-108): пустой или первая строка — version; иначе —
/// другой версии или не этой программы.
bool current_version(std::string_view text, std::string_view version);

/// Файл профиля; newline — перевод строки системы.
std::string write_profile(const Profile& profile, std::string_view newline);

struct LoadedProfile {
    Profile profile;  ///< без истории: она — в своём файле
    /// Нет строки версии или версия другая: файл не этой программы —
    /// профиль по умолчанию, файл — в копию profileN_corrupt_backup.txt.
    bool corrupt = false;
    /// Поля, сброшенные из-за значений вне смысла или границ.
    std::vector<std::string> reset_fields;
};

/// Разобрать файл профиля. Перевод строки — любой, метка BOM пропускается.
LoadedProfile read_profile(std::string_view text);

/// Новый файл истории: строка версии и заголовок.
std::string runs_file_header(std::string_view newline);

/// Состояние программы — aim_trainer.ini в папке по умолчанию: последний
/// открытый профиль (AUD-21), выбранная папка сохранений (D-33), окно
/// при закрытии (D-53) и наборы оборудования (D-89) — они у компьютера, а не
/// у профиля; настройки нейросети (D-98) — тоже, без ключа; раскладка окон
/// «Конструктора» (D-110) — тоже.
struct AppState {
    int last_profile = 1;
    std::string data_dir;               ///< пусто — папка по умолчанию
    std::optional<WindowState> window;  ///< нет — окно как при первом запуске
    std::optional<Lang> language;       ///< нет — язык системы (D-54)
    std::vector<HardwareSet> hardware;  ///< наборы оборудования (D-89)
    int hardware_selected = 0;  ///< номер выбранного с 1; 0 — без поправки
    AiSettings ai;  ///< нейросеть: поставщик, модели, предел, расход (D-98)
    std::optional<DockLayout> dock;  ///< раскладка «Конструктора»; нет — по умолчанию (D-110)

    friend bool operator==(const AppState&, const AppState&) = default;
};

std::string app_state_file_name();
std::string write_app_state(const AppState& state, std::string_view newline);
/// Нет файла, ключа или номер вне 1…4 — профиль 1; нет DataDir — пусто;
/// окно — только если есть все четыре числа и размер в границах; набор
/// оборудования — с именем, поправки — в границах на шаге, не больше
/// kMaxHardwareSets; выбранный вне списка — без поправки; раскладка — если
/// доли все и в границах (parse_dock).
AppState read_app_state(std::string_view text);

/// Файл игрока — то, что копируется в новую папку сохранений (D-33, D-35):
/// profileN.ini, profileN_runs.csv, profileN_health.csv,
/// profileN_scenario_runs.csv (D-97), их копии другой версии
/// profileN_old_*.csv (D-108), profileN_corrupt_backup.txt,
/// export_profileN_ГГГГММДД.csv, export_scenario_<номер>_ГГГГММДД.dpaim (D-97,
/// D-111).
bool is_player_file(std::string_view name);

/// Папка для файлов новой папки сохранений, заменённых копией из прежней
/// (D-35): backup_ГГГГММДД_ЧЧММ, со второй попытки — с «_N» на конце.
std::string backup_folder_name(const LocalTime& when, int attempt);

}  // namespace aim::core
