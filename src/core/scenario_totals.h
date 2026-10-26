#pragma once

// Итоги составных сценариев (D-97): строка profileN_scenario_runs.csv на
// каждое законченное прохождение — пройден ли, этапов, замеров, главная
// мера (медиана чистой реакции по всем попаданиям всех замеров
// прохождения, меньше — лучше), точность по всем выстрелам, время
// замеров. Рекорд сценария — по ключу сценария (scenario_key), как рекорд
// замера — по ключу набора (D-38): из итогов он выводится, а не хранится.
// Брошенное прохождение строки не пишет. Только текст: файлы — программа
// (app/player_files.h).

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/scenario_run.h"
#include "core/time.h"

namespace aim::core {

/// Первая строка файла — версия формата; вторая — заголовок столбцов.
inline constexpr std::string_view kScenarioRunsVersionLine = "# DP AIM Trainer scenario runs v2";
inline constexpr std::string_view kScenarioRunsHeader =
    "date,time,scenario,key,passed,stages,stages_passed,runs,hits,shots,accuracy,median_net_ms,"
    "play_ms";

/// Прохождение составного сценария.
struct ScenarioTotal {
    LocalTime when;
    /// Номер сценария (D-87, D-109): свой — с 1, предустановленный —
    /// preset_id; 0 — без сценария. В файле — scenario_ref.
    int scenario = 0;
    std::string key;  ///< ключ сценария (scenario_key)
    bool passed = false;
    int stages = 0;
    int stages_passed = 0;
    int runs = 0;  ///< замеров — попыток всех этапов
    int hits = 0;
    int shots = 0;
    double accuracy = 0.0;                ///< попадания / выстрелы, %
    std::optional<double> median_net_ms;  ///< главная мера; попаданий нет — пусто
    int play_ms = 0;                      ///< длительность замеров, вместе

    friend bool operator==(const ScenarioTotal&, const ScenarioTotal&) = default;
};

/// Имя файла итогов: profileN_scenario_runs.csv.
std::string scenario_runs_file_name(int profile);
/// Новый файл итогов: строка версии и заголовок.
std::string scenario_runs_header(std::string_view newline);

/// Итог прохождения по плану plan и его замерам runs; время и номер
/// сценария — у того, кто пишет.
ScenarioTotal scenario_total(const std::vector<Stage>& plan, const std::vector<StageRun>& runs,
                             int stages_passed, bool passed);

/// Строка файла без перевода строки.
std::string scenario_run_line(const ScenarioTotal& total);
/// Строка файла — прохождение; иное — пусто.
std::optional<ScenarioTotal> parse_scenario_run_line(std::string_view line);
/// Все прохождения файла по порядку; испорченные строки пропускаются, их
/// число — в skipped.
std::vector<ScenarioTotal> read_scenario_runs(std::string_view csv, std::size_t* skipped = nullptr);

/// Годится в рекорд: пройден и есть главная мера.
[[nodiscard]] bool counts_for_scenario_record(const ScenarioTotal& total);
/// Рекорд сценария с ключом key в totals: лучший годный по главной мере, из
/// равных — сыгранный раньше; нет — пусто.
std::optional<std::size_t> scenario_record(const std::vector<ScenarioTotal>& totals,
                                           std::string_view key);
/// Прохождений ключа key и из них пройденных.
struct ScenarioCounts {
    int runs = 0;
    int passed = 0;
};
ScenarioCounts scenario_counts(const std::vector<ScenarioTotal>& totals, std::string_view key);

}  // namespace aim::core
