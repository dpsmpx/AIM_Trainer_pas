#pragma once

// Опции замера словами файлов (D-97, D-111): ключ, строка конструктора,
// тип значения, слова или границы и что опция значит — по-английски: это
// не интерфейс, а разговор с нейросетью (D-98) и правила языка сценариев
// для неё. Одна таблица — у кода сценария (core/scenario_code.h) и
// операций нейросети (core/scenario_ops.h). Без окна и файлов.

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"
#include "core/measure.h"

namespace aim::core {

/// Значение опции: слово, да/нет или целое в границах.
enum class OptionType : std::uint8_t { Word, Flag, Number };

/// Опция: ключ файла сценария, строка конструктора, тип значения, слова
/// или границы и что она значит.
struct OptionSpec {
    std::string_view key;
    OptionRow row;
    OptionType type;
    std::array<std::string_view, 5> words{};
    int min = 0;
    int max = 0;
    std::string_view about;
};

/// Все опции — по порядку строк конструктора (OptionRow).
std::span<const OptionSpec> option_specs();
/// Опция с ключом key; нет — nullptr.
const OptionSpec* find_option_spec(std::string_view key);
/// Слова опции — непустые.
std::vector<std::string_view> spec_words(const OptionSpec& s);
/// Опция относится к замеру o: строка конструктора видна, а «Кнопки» и
/// «Жизни»/«Время» — ещё и та из двух опций строки, что у замера сейчас.
bool spec_applies(const MeasureOptions& o, const OptionSpec& s);
/// Значение опции key в o — словом файла (write_option_lines).
std::string option_word(const MeasureOptions& o, std::string_view key);
/// Значение опции s в o для JSON: слово — строкой, да/нет — логическим,
/// целое — числом.
Json option_value_json(const MeasureOptions& o, const OptionSpec& s);

}  // namespace aim::core
