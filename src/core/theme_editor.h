#pragma once

// Редактор темы без окна (D-51): рабочая копия темы — её цвета видны сразу
// на всех экранах; роль — из списка kThemeKeys, цвет роли — каналы красный,
// зелёный, синий и непрозрачность (0…255); «Как в основе» — цвет роли во
// встроенной теме, от которой тема пошла. Что и куда записать — решает
// программа: текст файла — write_theme_file (core/theme.h).

#include <string>
#include <tuple>

#include "core/layout.h"
#include "core/palette.h"
#include "core/theme.h"

namespace aim::core {

/// Ролей темы — строк списка редактора.
inline constexpr int kThemeRoles = static_cast<int>(std::tuple_size_v<decltype(kThemeKeys)>);
/// Каналов цвета: красный, зелёный, синий, непрозрачность.
inline constexpr int kColorChannels = 4;
/// Наибольшая прокрутка списка: первая видимая строка.
inline constexpr int kEditorMaxScroll = kThemeRoles - kEditorRows;

class ThemeEditor {
public:
    /// Править тему theme; base — встроенная тема, от которой она пошла;
    /// запишется темой игрока name; new_file — такого файла ещё нет (тема
    /// встроенная). Выбрана первая роль.
    void open(const Theme& theme, std::string base, std::string name, bool new_file);

    [[nodiscard]] const Theme& theme() const { return theme_; }
    [[nodiscard]] const std::string& base() const { return base_; }
    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] bool new_file() const { return new_file_; }
    /// Цвета отличаются от открытых.
    [[nodiscard]] bool changed() const { return !(theme_ == original_); }

    /// Выбранная роль (номер в kThemeKeys) и первая видимая строка списка.
    [[nodiscard]] int selected() const { return selected_; }
    [[nodiscard]] int scroll() const { return scroll_; }
    [[nodiscard]] const ThemeKey& key() const;
    [[nodiscard]] Rgba color() const { return theme_color(theme_, key()); }
    /// Канал channel цвета выбранной роли.
    [[nodiscard]] int channel(int channel) const;

    /// Выбрать роль (в границах); список прокручивается, чтобы её было видно.
    void select(int role);
    /// Прокрутить список на rows строк (в границах).
    void scroll_by(int rows);
    /// Канал цвета выбранной роли — value, в границах 0…255.
    void set_channel(int channel, int value);
    /// Цвет выбранной роли — как во встроенной теме base.
    void reset_role();

private:
    Theme theme_;
    Theme original_;
    std::string base_ = "dark";
    std::string name_;
    bool new_file_ = false;
    int selected_ = 0;
    int scroll_ = 0;
};

}  // namespace aim::core
