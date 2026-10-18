#pragma once

// Язык интерфейса (D-54): русский и английский. Исходные строки в коде —
// русские; tr — та же строка на языке сейчас, английская — из таблицы
// перевода (core/lang_en.cpp); нет перевода — русская. Что не переводится:
// журнал, файлы (ключи и пояснения тем, столбцы истории) — строки с
// пометкой «журнал». Полноту таблицы проверяет tools/check_lang.py.

#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace aim::core {

enum class Lang : std::uint8_t { Ru, En };

/// Язык интерфейса сейчас; по умолчанию — русский. Ставит программа: из
/// aim_trainer.ini или по языку системы.
[[nodiscard]] Lang lang();
void set_lang(Lang value);

/// Строка интерфейса на языке сейчас.
[[nodiscard]] std::string_view tr(std::string_view ru);
/// Строка с подстановками {}: перевод, затем std::vformat. У перевода те же
/// подстановки, что у русской (тест Lang).
template <class... Args>
std::string trf(std::string_view ru, const Args&... args) {
    return std::vformat(tr(ru), std::make_format_args(args...));
}

/// Пара таблицы перевода.
struct Translation {
    std::string_view ru;
    std::string_view en;
};
/// Таблица перевода на английский.
std::span<const Translation> english_table();

/// Слово языка в aim_trainer.ini и обратно: ru, en.
[[nodiscard]] std::string_view lang_word(Lang value);
[[nodiscard]] std::optional<Lang> parse_lang(std::string_view word);
/// Название языка на нём самом — строка «Язык» в настройках.
[[nodiscard]] std::string_view lang_name(Lang value);
/// Язык системы (D-54): первый из русского и английского в списке языков
/// системы (коды вида «ru», «en-US»); ни того ни другого — английский.
[[nodiscard]] Lang system_lang(std::span<const std::string_view> languages);

}  // namespace aim::core
