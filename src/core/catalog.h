#pragma once

// Каталог встроенных упражнений (D-105): встроенные сценарии kPresets и
// программы из нескольких этапов — с описанием, сложностью и метками
// (D-102). Запись каталога — номер: 0…kPresetCount − 1 — встроенный
// сценарий (тот же номер, что Scenario::builtin), дальше — программы.
// Записи каталога — предустановленные сценарии (D-109): живут в программе
// и не меняются; править — копией, своим сценарием игрока. Без окна и
// файлов.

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

/// Номер предустановленного сценария записи i (D-109): меньше нуля — не
/// совпадёт с номером своего (с 1, D-87).
constexpr int preset_id(int i) {
    return -(i + 1);
}
/// Запись каталога предустановленного с номером id; свой или не тот
/// номер — пусто.
std::optional<int> preset_entry(int id);
/// Все предустановленные по порядку каталога, с номерами preset_id.
std::vector<Scenario> preset_scenarios();
/// Сценарий в файлах игрока (D-109): предустановленный — словом записи,
/// свой — номером; и обратно: не то — пусто. Есть ли такой свой, знает
/// тот, кто читает.
std::string scenario_ref(int id);
std::optional<int> parse_scenario_ref(std::string_view text);

}  // namespace aim::core
