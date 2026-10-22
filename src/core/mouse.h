#pragma once

// Кнопки мыши — общие для времени клика (D-24) и правил попадания.

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace aim::core {

/// Логическая кнопка мыши — после перестановки кнопок для левши, как в
/// событиях SDL.
enum class MouseButton : std::uint8_t { Left, Middle, Right, X1, X2 };

/// Слова кнопок в файлах (реплей, файл здоровья).
inline constexpr std::array<std::string_view, 5> kButtonWords{"left", "middle", "right", "x1",
                                                              "x2"};

constexpr std::string_view button_word(MouseButton b) {
    return kButtonWords.at(static_cast<std::size_t>(b));
}

constexpr std::optional<MouseButton> parse_button(std::string_view word) {
    for (std::size_t i = 0; i < kButtonWords.size(); ++i)
        if (kButtonWords.at(i) == word) return static_cast<MouseButton>(i);
    return std::nullopt;
}

}  // namespace aim::core
