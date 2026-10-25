#pragma once

// Файл сценария scenarios/profileN/<номер>/scenario.ini (D-97): имя и
// этапы — «ключ=значение» с разделами, первая строка — версия формата.
// Опции вариантов — теми же словами, что в профиле (write_option_lines).
// Только текст: файлы — программа (app/player_files.h).
//
//   # DP AIM Trainer scenario v1
//   [scenario]
//   name=Разминка
//   version=3
//   difficulty=medium
//   description=Перед матчем: щелчок и флик
//   tags=разминка, CS2
//   author=dpsmpx
//
//   [stage.1]
//   pass_accuracy=80
//   pass_reaction_ms=0
//   attempts=3
//
//   [stage.1.variant.1]
//   stimulus=target
//   …
//
// Версия сценария, сложность, описание, метки и автор (D-102) — в разделе
// сценария; описание, метки и автор — только заданные. Версия формата от
// них не меняется: прежние программы незнакомые ключи пропускают.
//
// Этап с правилом «Усложнять» (D-100) — версия 2: в разделе этапа ещё
// adapt (ключ опции), adapt_easy, adapt_hard (значения словами опции) и
// adapt_steps. Без правила файл пишется версией 1, как прежде.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/scenarios.h"
#include "core/time.h"

namespace aim::core {

inline constexpr std::string_view kScenarioVersionLine = "# DP AIM Trainer scenario v1";
inline constexpr std::string_view kScenarioVersionLine2 = "# DP AIM Trainer scenario v2";
/// Имя файла сценария в его каталоге и копии файла, который не прочитан.
inline constexpr std::string_view kScenarioFileName = "scenario.ini";
inline constexpr std::string_view kScenarioBackupName = "scenario_corrupt_backup.txt";

/// Прочитанный файл сценария.
struct ScenarioFile {
    /// Файл этого формата и версии и в нём есть этап. Иначе — чужой,
    /// испорченный или новее: копия и сценарий по умолчанию (D-97).
    bool ok = false;
    /// Имя — clean_name; нет — пусто: имя даёт тот, кто читает.
    std::string name;
    /// Описание, сложность, метки, версия и автор — в границах (D-102);
    /// сложность задана в файле — difficulty_set.
    ScenarioAbout about;
    bool difficulty_set = false;
    /// Этапы по номерам разделов, не больше kMaxStages, в границах.
    std::vector<Stage> stages;
    /// Что сброшено к умолчанию или отброшено: ключи и разделы.
    std::vector<std::string> reset;
};

/// Текст файла сценария: имя и этапы как есть; с правилом «Усложнять» —
/// версия 2.
std::string write_scenario_file(std::string_view name, std::span<const Stage> stages,
                                const ScenarioAbout& about = {}, std::string_view newline = "\n");
/// Файл сценария из текста. Повтор ключа — последний; незнакомые ключи и
/// разделы — мимо; этап без вариантов, лишние этапы и варианты — в
/// сторону, в reset.
ScenarioFile read_scenario_file(std::string_view text);

/// Откуда сценарий списка после чтения его файла (D-97).
enum class ScenarioSource : std::uint8_t {
    File,     ///< из файла
    Profile,  ///< файла нет, имя и опции — из профиля прежней версии: файл записать
    Builtin,  ///< файла нет, встроенный — по набору: файл записать
    Broken,  ///< файл не прочитан: копия, сценарий по умолчанию, файл записать
    Missing,  ///< файла нет, сценарий свой — убрать из списка
};

/// Сценарий s списка профиля — по тексту его файла text (нет файла — пусто):
/// файл прочитан — имя и этапы из него, что сброшено — в reset; не прочитан
/// — встроенный по набору, свой — «Классика». Файла нет: from_profile —
/// имя и опции из профиля прежней версии остаются; встроенный — по набору;
/// свой — Missing. Имя встроенного без имени — имя набора; своего — пусто:
/// его даёт список без повтора (unique_name).
ScenarioSource settle_scenario(Scenario& s, std::optional<std::string_view> text, bool from_profile,
                               std::vector<std::string>& reset);

/// Имя файла экспорта сценария id (D-97): export_scenario_<номер>_ГГГГММДД.ini
/// в папке сохранений, как экспорт истории (D-33).
std::string scenario_export_name(int id, const LocalTime& when);
/// Файл экспорта сценария — файл игрока: копируется при смене папки.
bool is_scenario_export(std::string_view name);
/// Сценарий из прочитанного файла импорта f (D-97): этапы и всё о нём
/// (D-102) — из файла, имя — без повтора в list (нет — «Свой сценарий»), не
/// встроенный, без номера (его даёт number_scenarios).
Scenario imported_scenario(const ScenarioFile& f, const std::vector<Scenario>& list);

/// Ключ сценария (D-97): 16 шестнадцатеричных знаков от этапов к сути
/// (normalized_stage), варианты этапа — по ключу набора, правило
/// «Усложнять» — по его ключу (D-100), без имени.
/// Рекорд сценария — по нему, как рекорд замера — по ключу набора (D-38).
std::string scenario_key(std::span<const Stage> stages);

}  // namespace aim::core
