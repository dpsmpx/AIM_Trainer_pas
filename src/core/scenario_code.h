#pragma once

// Код сценария (D-111): сценарий целиком — один объект JSON, первым ключом
// — версия формата «"dpaim": 1» (D-108). Ключи и слова — латиницей, как в
// файлах (D-05); имя, описание и метки — любым языком.
//
//   {
//     "dpaim": 1,
//     "name": "Флики с усложнением",
//     "version": 1,
//     "difficulty": "hard",
//     "tags": ["флик", "усложнение"],
//     "stages": [
//       {
//         "pass": {"accuracy": 80},
//         "attempts": 3,
//         "ramp": {"option": "lifetime_ms", "easy": 700, "hard": 300, "steps": 5},
//         "variants": [
//           {"stimulus": "target", "action": "click", …}
//         ]
//       }
//     ]
//   }
//
// Запись — с автоформатом: один порядок ключей, отступ в два пробела,
// объект или массив без вложенных и не шире kCodeWidth — в строку; у
// варианта — опции, которые к нему относятся (spec_applies), у этапа —
// условие и попытки, когда они есть. Ключа нет — по умолчанию. Разбор:
// строгий — в редакторе: незнакомый ключ, не то слово, число вне границ —
// ошибка с местом и понятным текстом, сценарий не годится; мягкий — у
// файла с диска: значение не то — по умолчанию и в reset, файл не код
// этой версии — не годится (копия рядом, D-97). Только текст: файлы —
// программа (app/player_files.h).

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/scenarios.h"

namespace aim::core {

/// Версия формата кода — значение ключа «dpaim».
inline constexpr int kCodeVersion = 1;
/// Строка кода — не шире, знаков: шире — объект и массив по строкам.
inline constexpr int kCodeWidth = 80;

/// Место в тексте кода: байт с начала, строка и столбец (с 1; столбец — в
/// знаках UTF-8).
struct CodePlace {
    std::size_t at = 0;
    int line = 1;
    int column = 1;

    friend bool operator==(const CodePlace&, const CodePlace&) = default;
};
/// Место байта at в тексте text.
CodePlace place_of(std::string_view text, std::size_t at);

/// Ошибка кода: где и что не так — на языке интерфейса.
struct CodeError {
    CodePlace place;
    std::string message;
};

/// Как читать код: строго (редактор) или мягко (файл с диска).
enum class CodeMode : std::uint8_t { Strict, Lenient };

/// Прочитанный код сценария.
struct ScenarioCode {
    /// Годится: это код этой версии, в нём есть этап; строго — ещё и без
    /// единой ошибки.
    bool ok = false;
    /// Имя — clean_name; нет — пусто: имя даёт тот, кто читает.
    std::string name;
    /// Всё о сценарии (D-102) и этапы (D-97) — в границах.
    ScenarioAbout about;
    std::vector<Stage> stages;
    /// Мягко: что сброшено к умолчанию или отброшено — путь ключа
    /// («stage.1.variant.2.size»).
    std::vector<std::string> reset;
    /// Не годится — почему и где (у мягкого — только когда это не код).
    std::optional<CodeError> error;
};

/// Код сценария с автоформатом; newline — перевод строки.
std::string write_scenario_code(std::string_view name, std::span<const Stage> stages,
                                const ScenarioAbout& about = {}, std::string_view newline = "\n");
/// Код из текста; метка BOM в начале — мимо, место ошибки — в тексте без
/// неё.
ScenarioCode read_scenario_code(std::string_view text, CodeMode mode);
/// Код, переписанный автоформатом: строго прочитан — заново; иначе —
/// ошибка разбора.
struct FormattedCode {
    std::string text;
    std::optional<CodeError> error;
};
FormattedCode format_scenario_code(std::string_view text, std::string_view newline = "\n");

}  // namespace aim::core
