#pragma once

// История замеров profileN_runs.csv — свой формат с версией (D-38): каждый
// законченный замер — строка со всеми параметрами и мерами. Только текст:
// файлы — платформа и программа.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/game.h"
#include "core/measure.h"
#include "core/time.h"

namespace aim::core {

/// Замер в истории: когда и итог без списка реакций.
struct RunRecord {
    LocalTime when;
    GameSummary summary;
};

/// Первая строка файла — версия формата; вторая — заголовок столбцов.
/// Версия 9 — с волной и стрейфом 3D в конце строки (D-103): опции `wave`
/// и `strafe`, доля удержания `hold_pct` и возврат после разворота
/// `return_ms`; строки до неё — без них. Версия 8 — столбцы версии 7; новое — признаки у 3D (опция
/// `cue`, ложных и выстрелов после них в тех же столбцах) и угол наводки у них (D-86). Версия 7 — с
/// префайром и перебежкой в конце строки: опция и средний угол наводки (D-67), перебежка (D-66), и
/// новое значение сцены «два прохода» (`doors`, D-66); строки до неё — без них. Версия 6 — с
/// пустыми пробами, подсказкой и выбором кнопки в конце строки: опция, пустых проб и щелчков в них
/// (D-83), опция подсказки, ложных подсказок и щелчков после них (D-86), кнопки у смены цвета и
/// ошибок выбора (D-84), набор оборудования и его поправка (D-89); строки до неё — без них. Версия
/// 5 — с чистой реакцией и вычетом в конце строки: средняя и медиана чистой, реакций с вычетом
/// вывода кадра, средний вывод, опрос мыши (D-75); строки до неё — без вычета, чистая — как
/// измеренная. Версия 4 — с опциями 3D: сцена, дальность, ходьба (D-60, D-61); версия 3 — с числом
/// целей и ускорением (D-56, D-57), 3D — проход, любая дальность, ходьба — как по умолчанию (набор
/// прежних 3D-замеров не меняется); версия 2 — с полем замера (D-52), одна цель без ускорения;
/// строки версии 1 — ещё и без поля, поле 800×600.
inline constexpr std::string_view kRunsVersionLine = "# DP AIM Trainer runs v9";
inline constexpr std::string_view kRunsHeader =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h,targets,speedup,arena,range,"
    "walking,net_avg_ms,net_median_ms,display_hits,display_ms,input_ms,catch,catch_trials,"
    "catch_clicks,cue,cue_false,cue_false_clicks,choice,choice_errors,hardware,correction_ms,"
    "prefire,aim_angle,dash,wave,strafe,hold_pct,return_ms";
/// Заголовок версий 7 и 8.
inline constexpr std::string_view kRunsVersionLineV8 = "# DP AIM Trainer runs v8";
inline constexpr std::string_view kRunsHeaderV8 =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h,targets,speedup,arena,range,"
    "walking,net_avg_ms,net_median_ms,display_hits,display_ms,input_ms,catch,catch_trials,"
    "catch_clicks,cue,cue_false,cue_false_clicks,choice,choice_errors,hardware,correction_ms,"
    "prefire,aim_angle,dash";
inline constexpr std::string_view kRunsVersionLineV7 = "# DP AIM Trainer runs v7";
inline constexpr std::string_view kRunsVersionLineV6 = "# DP AIM Trainer runs v6";
inline constexpr std::string_view kRunsHeaderV6 =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h,targets,speedup,arena,range,"
    "walking,net_avg_ms,net_median_ms,display_hits,display_ms,input_ms,catch,catch_trials,"
    "catch_clicks,cue,cue_false,cue_false_clicks,choice,choice_errors,hardware,correction_ms";
inline constexpr std::string_view kRunsVersionLineV5 = "# DP AIM Trainer runs v5";
inline constexpr std::string_view kRunsHeaderV5 =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h,targets,speedup,arena,range,"
    "walking,net_avg_ms,net_median_ms,display_hits,display_ms,input_ms";
inline constexpr std::string_view kRunsVersionLineV4 = "# DP AIM Trainer runs v4";
inline constexpr std::string_view kRunsHeaderV4 =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h,targets,speedup,arena,range,"
    "walking";
inline constexpr std::string_view kRunsVersionLineV3 = "# DP AIM Trainer runs v3";
inline constexpr std::string_view kRunsHeaderV3 =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h,targets,speedup";
inline constexpr std::string_view kRunsVersionLineV2 = "# DP AIM Trainer runs v2";
inline constexpr std::string_view kRunsHeaderV2 =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h";
inline constexpr std::string_view kRunsVersionLineV1 = "# DP AIM Trainer runs v1";
inline constexpr std::string_view kRunsHeaderV1 =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end";

/// Дата ГГГГ-ММ-ДД и время ЧЧ:ММ:СС — как в истории; не они — пусто.
std::optional<LocalTime> parse_when(std::string_view date, std::string_view time);

/// Строка истории без перевода строки.
std::string run_line(const RunRecord& run);
/// Строка истории — замер; не та строка (заголовок, иное число полей, не
/// число) — пусто.
std::optional<RunRecord> parse_run_line(std::string_view line);
/// Все замеры файла по порядку; испорченные строки пропускаются, их число —
/// в skipped.
std::vector<RunRecord> read_runs(std::string_view csv, std::size_t* skipped = nullptr);
/// Файл версии 1–5: тот же текст с первыми двумя строками версии 6 —
/// новые строки дописываются под верный заголовок, прежние остаются как
/// были. Другой файл — пусто.
std::optional<std::string> upgrade_runs_header(std::string_view csv, std::string_view newline);

/// Имя файла экспорта: export_profileN_ГГГГММДД.csv.
std::string export_file_name(int profile, const LocalTime& when);

/// Слово причины конца в файле и обратно.
std::string_view end_word(EndReason end);
std::optional<EndReason> parse_end(std::string_view word);

}  // namespace aim::core
