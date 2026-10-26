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

/// Первая строка файла — версия формата; вторая — заголовок столбцов. До
/// выпуска формат один (D-108): файл другой версии не читается — программа
/// откладывает его копией и начинает заново. Версия 10 — столбцы прежней
/// 9-й; в файлах 9-й могли остаться строки ещё более ранних версий под
/// дописанным заголовком, в 10-й — только строки этих столбцов.
inline constexpr std::string_view kRunsVersionLine = "# DP AIM Trainer runs v10";
inline constexpr std::string_view kRunsHeader =
    "date,time,seed,stimulus,action,buttons,moving,appear,bombs,size,lifetime_ms,ending,lives,"
    "duration_s,score,hits,shots,misses,expired,tracked,max_combo,accuracy,precision,"
    "avg_reaction_ms,median_reaction_ms,run_ms,end,field_w,field_h,targets,speedup,arena,range,"
    "walking,net_avg_ms,net_median_ms,display_hits,display_ms,input_ms,catch,catch_trials,"
    "catch_clicks,cue,cue_false,cue_false_clicks,choice,choice_errors,hardware,correction_ms,"
    "prefire,aim_angle,dash,wave,strafe,hold_pct,return_ms";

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

/// Имя файла экспорта: export_profileN_ГГГГММДД.csv.
std::string export_file_name(int profile, const LocalTime& when);

/// Слово причины конца в файле и обратно.
std::string_view end_word(EndReason end);
std::optional<EndReason> parse_end(std::string_view word);

}  // namespace aim::core
