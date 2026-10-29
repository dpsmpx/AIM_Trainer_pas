#pragma once

// Код сценария в окне «Код» (D-111) — что программа знает о тексте:
// подсветка ключей, строк и чисел; что подчеркнуть у ошибки; подсказки
// ключей и значений по месту курсора — допустимые здесь, с подписью и
// границами для игрока; заготовки «+ этап», «+ вариант», «+ условие»,
// «+ усложнять»; автоформат, после которого курсор — у того же значения.
// Разбор места курсора — свой и терпимый: код, который набирают, почти
// всегда с ошибкой. Без окна: правка текста — core/text_edit.h, разбор и
// запись кода — core/scenario_code.h.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/scenario_code.h"
#include "core/text_edit.h"

namespace aim::core {

// ---- Подсветка и ошибка ----

/// Род куска кода — его цвет.
enum class CodeToken : std::uint8_t {
    Key,     ///< строка перед «:»
    String,  ///< прочие строки
    Number,
    Word,   ///< true, false, null и прочие слова без кавычек
    Punct,  ///< скобки, «:», «,»
};
/// Кусок строки кода: байты [begin, end) строки и род.
struct CodeSpan {
    std::size_t begin = 0;
    std::size_t end = 0;
    CodeToken token = CodeToken::Punct;

    friend bool operator==(const CodeSpan&, const CodeSpan&) = default;
};
/// Куски строки line (без перевода строки) по порядку; пробелы — вне
/// кусков. Строка без закрывающей кавычки — до конца строки.
std::vector<CodeSpan> highlight_line(std::string_view line);

/// Что подчеркнуть у ошибки в байте at: строка, число или слово, что там
/// начинается, иначе — один знак; конец текста — пусто (at, at).
std::pair<std::size_t, std::size_t> error_range(std::string_view text, std::size_t at);

// ---- Место курсора ----

/// В каком объекте или списке курсор.
enum class CodeScope : std::uint8_t {
    None,  ///< вне сценария или там, где подсказок нет
    Root,  ///< сценарий: имя, о сценарии, этапы
    Tags,
    Stages,
    Stage,
    Pass,  ///< условие этапа
    Ramp,  ///< «Усложнять» этапа
    Variants,
    Variant,
};

/// Место курсора в коде.
struct CodeContext {
    CodeScope scope = CodeScope::None;
    int stage = -1;    ///< номер этапа курсора с 0; вне этапа — -1
    int variant = -1;  ///< номер варианта с 0; вне — -1
    bool key = false;  ///< курсор — на месте ключа; иначе — значения ключа name
    std::string name;
    std::string prefix;  ///< набранное начало ключа или значения
    std::size_t from = 0;  ///< набранное занимает [from, to): его заменит подсказка
    std::size_t to = 0;
    bool comma_before = false;  ///< ключу нужна запятая перед ним
    bool comma_after = false;  ///< и после значения: дальше — ещё ключ
    /// Ключи объекта курсора, кроме набираемого, и их значения словами
    /// (строка — без кавычек; объект и список — пусто).
    std::vector<std::pair<std::string, std::string>> members;
};
CodeContext code_context(std::string_view text, std::size_t caret);

// ---- Подсказки ----

/// Подсказка: что вставить и что это для игрока.
struct CodeHint {
    std::string label;   ///< ключ или значение, как в коде
    std::string about;   ///< для игрока: подпись, значения, границы
    std::string insert;  ///< вместо [from, to) — набранного
    std::size_t from = 0;
    std::size_t to = 0;
    std::size_t caret = 0;  ///< курсор после вставки — от начала insert
    std::size_t select = 0;  ///< столько байт за курсором — выделить
};
/// Подсказки на месте курсора: на месте ключа — ключи, которых в объекте
/// ещё нет и которые к нему относятся (у варианта — опции его замера);
/// на месте значения — слова опции, да или нет, а у числа — одна
/// подсказка с границами. Набранное начало отбирает (без учёта регистра
/// латиницы). Ключ вставляется со значением по умолчанию — оно выделено.
std::vector<CodeHint> code_hints(std::string_view text, std::size_t caret);
/// Подсказку hint — в текст edit на место курсора (одной правкой).
void apply_hint(TextEdit& edit, const CodeHint& hint);

// ---- Заготовки и автоформат ----

enum class Snippet : std::uint8_t {
    Stage,  ///< «+ этап»: после этапа курсора — его вариант без условия
    Variant,  ///< «+ вариант»: копия варианта курсора в его этапе
    Condition,  ///< «+ условие»: условие по умолчанию (set_default_condition)
    Ramp,  ///< «+ усложнять»: первая опция, которую можно усложнять
};

/// Код после правки и курсор в нём; не вышло — error и прежний текст.
struct CodeChange {
    std::string text;
    std::size_t caret = 0;
    std::optional<CodeError> error;
};
/// Заготовка snippet у этапа и варианта курсора (вне этапа — у
/// последнего): код без ошибок — меняется сценарий, код пишется заново
/// автоформатом, курсор — на новом; с ошибкой — она, ничего не меняется.
CodeChange insert_snippet(std::string_view text, std::size_t caret, Snippet snippet);
/// Автоформат (format_scenario_code): курсор — после стольких же
/// непробельных знаков, сколько было до него; с ошибкой — она.
CodeChange format_code(std::string_view text, std::size_t caret);

}  // namespace aim::core
