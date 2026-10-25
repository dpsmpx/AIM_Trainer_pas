#pragma once

// Каталог встроенных упражнений (D-105): встроенные сценарии kPresets и
// программы из нескольких этапов — с описанием, сложностью и метками
// (D-102). Запись каталога — номер: 0…kPresetCount − 1 — встроенный
// сценарий (тот же номер, что Scenario::builtin), дальше — программы.
// «Добавить» — сценарий записи в конец списка игрока; список сам не
// растёт. Без окна и файлов.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/measure.h"
#include "core/scenarios.h"

namespace aim::core {

/// Программ из нескольких этапов в каталоге и записей всего.
inline constexpr int kProgramCount = 6;
inline constexpr int kCatalogSize = kPresetCount + kProgramCount;
/// Этап программы без условия — по времени, секунд.
inline constexpr int kProgramStageS = 60;

/// Имя записи i — по-русски, как в файлах (показ — tr): у встроенного —
/// имя набора, у программы — своё.
std::string_view catalog_name(int i);
/// Слово записи i в профиле: у встроенного — прежнее («color»…), у
/// программы — своё («warmup5»…); и обратно.
std::string_view catalog_word(int i);
std::optional<int> parse_catalog_word(std::string_view word);
/// Описание записи i для игрока, на языке интерфейса.
std::string catalog_description(int i);
/// Сложность и метки записи i (метки — на языке интерфейса).
Difficulty catalog_difficulty(int i);
std::vector<std::string> catalog_tags(int i);

/// Сценарий записи i: имя, этапы (у встроенного — опции набора с
/// settings), сложность и метки; у программы — ещё описание. Встроенный —
/// builtin = i; номер не выдан (number_scenarios).
Scenario catalog_scenario(int i, const PresetSettings& settings = {});
/// Этапы сценария словами — по строке на этап: виды вариантов, окончание,
/// условие и «Усложнять» (D-100).
std::vector<std::string> stages_in_words(const Scenario& s);
/// Опции показа первого этапа: первый вариант, с «Усложнять» — на первой
/// ступени.
MeasureOptions first_stage_preview(const Scenario& s);
/// В списке есть сценарий записи i (его builtin).
bool catalog_in_list(const std::vector<Scenario>& list, int i);
/// «Добавить» запись i в конец списка: copy — копией (имя без повтора, не
/// встроенный), иначе — сам встроенный, если его в списке нет. Список
/// полон или уже есть — false.
bool add_from_catalog(std::vector<Scenario>& list, int i, bool copy);

}  // namespace aim::core
