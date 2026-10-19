#pragma once

// Сценарии меню (D-65): список игрока — встроенные и свои, у каждого имя и
// все опции замера (D-37). Список — в профиле (core/profile.h, файл —
// core/profile_file.h); рекорды и реплеи — по параметрам (D-38, D-39), имя
// — только подпись.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/measure.h"

namespace aim::core {

/// Сценариев в списке — не больше.
inline constexpr int kMaxScenarios = 100;
/// Имя сценария — не длиннее, знаков.
inline constexpr int kMaxScenarioName = 40;
/// Имя «Своего набора» прежних профилей в списке и замера, параметров
/// которого в списке нет (D-65).
inline constexpr std::string_view kCustomScenarioName = "Свой сценарий";

struct Scenario {
    /// Имя, как ввёл игрок; у встроенного, пока его не переименовали, —
    /// имя набора kPresets (показывается на языке интерфейса).
    std::string name;
    MeasureOptions options;
    /// Встроенный: номер в kPresets — по нему «Вернуть встроенные» знает,
    /// каких нет. Правка опций и имени его не снимает.
    std::optional<int> builtin;

    friend bool operator==(const Scenario&, const Scenario&) = default;
};

/// Встроенный сценарий index: опции набора с общими настройками settings —
/// по умолчанию или прежнего профиля (D-65: они переходят во встроенные).
Scenario builtin_scenario(int index, const PresetSettings& settings = {});
/// Все встроенные по порядку kPresets.
std::vector<Scenario> builtin_scenarios(const PresetSettings& settings = {});
/// «Вернуть встроенные»: встроенные, которых в списке нет, — в конец, с
/// исходными параметрами; изменённые игроком остаются. Возвращает, сколько
/// добавлено (список не длиннее kMaxScenarios).
int restore_builtins(std::vector<Scenario>& list);
/// Встроенных, которых в списке нет.
int missing_builtins(const std::vector<Scenario>& list);

/// Имя сценария для игрока: имя встроенного или kCustomScenarioName — на
/// языке интерфейса (в файле — по-русски), иначе — как ввёл игрок.
std::string scenario_title(const Scenario& s);
/// Описание сценария под плашкой: у встроенного того же вида, что его
/// набор, — описание набора, иначе — опции.
std::string scenario_description(const Scenario& s);
/// Имя замера с опциями options в рекордах, истории и итоге: сценарий
/// списка с теми же параметрами (options_key); нет такого —
/// kCustomScenarioName.
std::string run_title(const std::vector<Scenario>& list, const MeasureOptions& options);

/// Имя из ввода: без управляющих знаков, без пробелов по краям, не длиннее
/// kMaxScenarioName знаков UTF-8.
std::string clean_name(std::string_view name);
/// Имя, которого в списке нет: base, затем «base 2», «base 3»… Сценарий
/// skip не в счёт: его же имя — не повтор.
std::string unique_name(const std::vector<Scenario>& list, std::string_view base, int skip = -1);
/// Поле имени после ввода text: без управляющих знаков, не длиннее
/// kMaxScenarioName знаков; пробелы — как набраны (края обрежет clean_name).
std::string append_name(std::string_view name, std::string_view text);
/// Знаков UTF-8 в строке.
int utf8_length(std::string_view s);
/// Строка без последнего знака UTF-8 (Backspace в поле имени).
std::string drop_last_char(std::string_view s);

}  // namespace aim::core
