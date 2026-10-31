#include "core/edit_menu.h"

#include <algorithm>
#include <array>

#include "core/ai_syntax.h"
#include "core/code_assist.h"
#include "core/lang.h"

namespace aim::core {

namespace {

// Строки меню по порядку (D-111).
constexpr std::array kMenuCommands{EditCommand::Cut,    EditCommand::Copy,
                                   EditCommand::Paste,  EditCommand::SelectAll,
                                   EditCommand::Format, EditCommand::Syntax};

}  // namespace

std::optional<EditCommand> edit_shortcut(char letter, bool shift) {
    switch (letter) {
        case 'x':
        case 'X': return EditCommand::Cut;
        case 'c':
        case 'C': return EditCommand::Copy;
        case 'v':
        case 'V': return EditCommand::Paste;
        case 'a':
        case 'A': return EditCommand::SelectAll;
        case 'z':
        case 'Z': return shift ? EditCommand::Redo : EditCommand::Undo;
        case 'y':
        case 'Y': return EditCommand::Redo;
        default: return std::nullopt;
    }
}

std::string_view command_label(EditCommand command) {
    switch (command) {
        case EditCommand::Cut: return tr("Вырезать");
        case EditCommand::Copy: return tr("Копировать");
        case EditCommand::Paste: return tr("Вставить");
        case EditCommand::SelectAll: return tr("Выделить всё");
        case EditCommand::Format: return tr("Форматировать");
        case EditCommand::Undo: return tr("Отменить");
        case EditCommand::Redo: return tr("Повторить");
        case EditCommand::Syntax: return tr("Копировать синтаксис для ИИ");
    }
    return {};
}

bool command_enabled(EditCommand command, const TextEdit& edit, bool clipboard_has_text) {
    switch (command) {
        case EditCommand::Cut:
        case EditCommand::Copy: return edit.has_selection();
        case EditCommand::Paste: return clipboard_has_text;
        case EditCommand::Undo: return edit.can_undo();
        case EditCommand::Redo: return edit.can_redo();
        case EditCommand::SelectAll:
        case EditCommand::Format:
        case EditCommand::Syntax: return true;
    }
    return false;
}

EditOutcome run_command(EditCommand command, TextEdit& edit, std::string_view clipboard) {
    EditOutcome out;
    if (!command_enabled(command, edit, !clipboard.empty())) return out;
    switch (command) {
        case EditCommand::Cut: out.clipboard = edit.cut(); break;
        case EditCommand::Copy: out.clipboard = edit.selected(); break;
        case EditCommand::Paste: edit.paste(clipboard); break;
        case EditCommand::SelectAll: edit.select_all(); break;
        case EditCommand::Format: {
            CodeChange f = format_code(edit.text(), edit.caret());
            if (f.error) {
                out.error = std::move(f.error);
                break;
            }
            edit.replace_all(f.text, f.caret);
            break;
        }
        case EditCommand::Undo: (void)edit.undo(); break;
        case EditCommand::Redo: (void)edit.redo(); break;
        case EditCommand::Syntax: out.clipboard = ai_syntax(); break;
    }
    return out;
}

void EditMenu::open(Vec2 at, const Rect& bounds, const TextEdit& edit, bool clipboard_has_text) {
    const int height = static_cast<int>(kMenuCommands.size()) * kEditMenuRow;
    auto x = static_cast<int>(at.x);
    auto y = static_cast<int>(at.y);
    // Не влезает — по другую сторону точки; и так не влезает — к краю.
    if (x + kEditMenuWidth > bounds.x2) x -= kEditMenuWidth;
    if (y + height > bounds.y2) y -= height;
    x = std::clamp(x, bounds.x1, std::max(bounds.x1, bounds.x2 - kEditMenuWidth));
    y = std::clamp(y, bounds.y1, std::max(bounds.y1, bounds.y2 - height));
    rows_.clear();
    for (std::size_t i = 0; i < kMenuCommands.size(); ++i) {
        const int top = y + static_cast<int>(i) * kEditMenuRow;
        rows_.push_back({.command = kMenuCommands[i],
                         .rect = {x, top, x + kEditMenuWidth, top + kEditMenuRow - 1},
                         .enabled = command_enabled(kMenuCommands[i], edit, clipboard_has_text)});
    }
}

Rect EditMenu::frame() const {
    if (rows_.empty()) return {};
    return {rows_.front().rect.x1, rows_.front().rect.y1, rows_.back().rect.x2,
            rows_.back().rect.y2};
}

int EditMenu::row_at(Vec2 p) const {
    for (std::size_t i = 0; i < rows_.size(); ++i)
        if (rows_[i].rect.contains(p)) return static_cast<int>(i);
    return -1;
}

std::optional<EditCommand> EditMenu::click(Vec2 p) {
    const int i = row_at(p);
    if (i < 0) {
        close();
        return std::nullopt;
    }
    const EditMenuRow& row = rows_[static_cast<std::size_t>(i)];
    if (!row.enabled) return std::nullopt;
    const EditCommand command = row.command;
    close();
    return command;
}

}  // namespace aim::core
