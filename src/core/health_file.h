#pragma once

// Файл здоровья profileN_health.csv (D-88, D-96): сессии замера здоровья с
// каждой пробой — только текст; файл — программа (app/player_files.h).
// Первая строка — версия, затем два заголовка; сессия — строка «s», под
// ней её пробы — строки «p»:
//
//   # DP AIM Trainer health v1
//   # s,date,time,protocol,series,complete,slow_frames_pct,raw_input,...
//   # p,kind,signal_ns,click_ns,reaction_ms,net_ms,display_ms,input_ms,...
//   s,2026-10-22,20:00:05,3min,1,1,0.2,1,0,0,1,7.5,3,0,0,0,Windows; 144 Гц
//   p,response,1523400000,1801200000,277.8,262.1,12.5,1,2.2,left,1
//
// Время проб — нс от начала сессии, реакции — мс кратчайшей записью,
// которая читается в то же число. Сессия с испорченной строкой не
// читается целиком: без пробы меры были бы другими.

#include <string>
#include <string_view>
#include <vector>

#include "core/health.h"

namespace aim::core {

inline constexpr std::string_view kHealthVersionLine = "# DP AIM Trainer health v1";
inline constexpr std::string_view kHealthSessionHeader =
    "# s,date,time,protocol,series,complete,slow_frames_pct,raw_input,focus_lost,resized,"
    "survey,sleep_h,sleepiness,caffeine,alcohol,unwell,hardware";
inline constexpr std::string_view kHealthProbeHeader =
    "# p,kind,signal_ns,click_ns,reaction_ms,net_ms,display_ms,input_ms,correction_ms,button,"
    "raw";

/// Файл здоровья профиля: profileN_health.csv.
[[nodiscard]] std::string health_file_name(int profile);
/// Три первые строки нового файла.
[[nodiscard]] std::string health_file_header(std::string_view newline);
/// Сессия — строка «s» и строки «p», каждая с newline.
[[nodiscard]] std::string health_session_text(const HealthSession& session,
                                              std::string_view newline);

struct HealthFile {
    std::vector<HealthSession> sessions;  ///< по порядку файла
    int skipped = 0;  ///< сессий с испорченной строкой — не прочитаны
    bool known = false;  ///< первая строка — версия файла здоровья
};
/// Текст файла здоровья; чужой файл (нет строки версии) — known = false.
[[nodiscard]] HealthFile read_health(std::string_view text);

/// Ключ оборудования для файла: без запятых и переводов строки.
[[nodiscard]] std::string clean_health_key(std::string_view key);

/// Слова протокола и типа пробы в файле и обратно.
[[nodiscard]] std::string_view protocol_word(HealthProtocol protocol);
[[nodiscard]] std::optional<HealthProtocol> parse_protocol(std::string_view word);
[[nodiscard]] std::string_view probe_word(ProbeKind kind);
[[nodiscard]] std::optional<ProbeKind> parse_probe(std::string_view word);

}  // namespace aim::core
