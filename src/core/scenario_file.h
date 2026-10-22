#pragma once

// Файл сценария scenarios/profileN/<номер>/scenario.ini (D-97): имя и
// этапы — «ключ=значение» с разделами, первая строка — версия формата.
// Опции вариантов — теми же словами, что в профиле (write_option_lines).
// Только текст: файлы — программа (app/player_files.h).
//
//   # DP AIM Trainer scenario v1
//   [scenario]
//   name=Разминка
//
//   [stage.1]
//   pass_accuracy=80
//   pass_reaction_ms=0
//   attempts=3
//
//   [stage.1.variant.1]
//   stimulus=target
//   …

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/scenarios.h"

namespace aim::core {

inline constexpr std::string_view kScenarioVersionLine = "# DP AIM Trainer scenario v1";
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
    /// Этапы по номерам разделов, не больше kMaxStages, в границах.
    std::vector<Stage> stages;
    /// Что сброшено к умолчанию или отброшено: ключи и разделы.
    std::vector<std::string> reset;
};

/// Текст файла сценария: имя и этапы как есть.
std::string write_scenario_file(std::string_view name, std::span<const Stage> stages,
                                std::string_view newline = "\n");
/// Файл сценария из текста. Повтор ключа — последний; незнакомые ключи и
/// разделы — мимо; этап без вариантов, лишние этапы и варианты — в
/// сторону, в reset.
ScenarioFile read_scenario_file(std::string_view text);

/// Ключ сценария (D-97): 16 шестнадцатеричных знаков от этапов к сути
/// (normalized_stage), варианты этапа — по ключу набора, без имени.
/// Рекорд сценария — по нему, как рекорд замера — по ключу набора (D-38).
std::string scenario_key(std::span<const Stage> stages);

}  // namespace aim::core
