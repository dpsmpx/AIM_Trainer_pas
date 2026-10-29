#pragma once

// Файл своего сценария scenarios/profileN/<номер>/scenario.dpaim (D-97,
// D-111): код сценария JSON (core/scenario_code.h), с диска — мягким
// разбором; до выпуска версия одна, прежние форматы не читаются (D-108).
// Здесь — что программа делает с файлом: сценарий из текста, имена файлов
// экспорта, сценарий «Загрузить» и ключ сценария для рекорда. Только
// текст: файлы — программа (app/player_files.h).

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/scenario_code.h"
#include "core/scenarios.h"
#include "core/time.h"

namespace aim::core {

/// Имя файла сценария в его каталоге и копии файла, который не прочитан.
inline constexpr std::string_view kScenarioFileName = "scenario.dpaim";
inline constexpr std::string_view kScenarioBackupName = "scenario_corrupt_backup.txt";

/// Откуда свой сценарий после чтения его файла (D-97, D-109).
enum class ScenarioSource : std::uint8_t {
    File,  ///< из файла
    Broken,  ///< файл не прочитан: копия, «Классика», файл записать
    Missing,  ///< файла нет — убрать из списка
};

/// Свой сценарий s — по тексту его файла text (нет файла — пусто): код
/// прочитан мягко — имя, этапы и всё о нём из него, что сброшено — в reset;
/// не код этой версии — «Классика» без имени (его даёт список без повтора,
/// unique_name); нет — Missing. Предустановленные файлов не имеют — они в
/// программе (D-109).
ScenarioSource settle_scenario(Scenario& s, std::optional<std::string_view> text,
                               std::vector<std::string>& reset);

/// Имя файла экспорта сценария id (D-97, D-111):
/// export_scenario_<номер>_ГГГГММДД.dpaim в папке сохранений, как экспорт
/// истории (D-33).
std::string scenario_export_name(int id, const LocalTime& when);
/// Файл экспорта сценария — файл игрока: копируется при смене папки.
bool is_scenario_export(std::string_view name);
/// Сценарий из прочитанного кода c файла «Загрузить» (D-97, D-111): этапы
/// и всё о нём (D-102) — из кода, имя — без повтора в list (нет — «Свой
/// сценарий»), не встроенный, без номера (его даёт number_scenarios).
Scenario imported_scenario(const ScenarioCode& c, const std::vector<Scenario>& list);

/// Ключ сценария (D-97): 16 шестнадцатеричных знаков от этапов к сути
/// (normalized_stage), варианты этапа — по ключу набора, правило
/// «Усложнять» — по его ключу (D-100), без имени.
/// Рекорд сценария — по нему, как рекорд замера — по ключу набора (D-38).
std::string scenario_key(std::span<const Stage> stages);

}  // namespace aim::core
