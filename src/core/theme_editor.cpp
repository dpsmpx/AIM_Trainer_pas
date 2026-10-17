#include "core/theme_editor.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace aim::core {

void ThemeEditor::open(const Theme& theme, std::string base, std::string name, bool new_file) {
    theme_ = theme;
    original_ = theme;
    base_ = std::move(base);
    name_ = std::move(name);
    new_file_ = new_file;
    selected_ = 0;
    scroll_ = 0;
}

const ThemeKey& ThemeEditor::key() const {
    return kThemeKeys.at(static_cast<std::size_t>(selected_));
}

int ThemeEditor::channel(int channel) const {
    const Rgba c = color();
    switch (channel) {
        case 0: return c.r;
        case 1: return c.g;
        case 2: return c.b;
        default: return c.a;
    }
}

void ThemeEditor::select(int role) {
    selected_ = std::clamp(role, 0, kThemeRoles - 1);
    if (selected_ < scroll_) scroll_ = selected_;
    if (selected_ >= scroll_ + kEditorRows) scroll_ = selected_ - kEditorRows + 1;
}

void ThemeEditor::scroll_by(int rows) {
    scroll_ = std::clamp(scroll_ + rows, 0, kEditorMaxScroll);
}

void ThemeEditor::set_channel(int channel, int value) {
    const auto v = static_cast<std::uint8_t>(std::clamp(value, 0, 255));
    Rgba& c = theme_color(theme_, key());
    switch (channel) {
        case 0: c.r = v; break;
        case 1: c.g = v; break;
        case 2: c.b = v; break;
        default: c.a = v; break;
    }
}

void ThemeEditor::reset_role() {
    const BuiltinTheme* b = builtin_theme(base_);
    const Theme& base = b != nullptr ? b->theme : kThemes.front().theme;
    theme_color(theme_, key()) = theme_color(base, key());
}

}  // namespace aim::core
