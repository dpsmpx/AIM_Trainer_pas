#pragma once

// Команды правки окна «Код» (D-110, D-111): «Вырезать», «Копировать»,
// «Вставить», «Выделить всё», «Форматировать», отмена и повтор — по
// сочетанию с Ctrl и из контекстного меню (правая кнопка). Без окна и
// буфера обмена: текст буфера даёт и берёт программа
// (platform/clipboard.h); меню рисует она же по строкам отсюда.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/layout.h"
#include "core/scenario_code.h"
#include "core/target.h"
#include "core/text_edit.h"

namespace aim::core {

/// Syntax — синтаксис языка сценариев для нейросети в буфер (D-111,
/// core/ai_syntax.h).
enum class EditCommand : std::uint8_t { Cut, Copy, Paste, SelectAll, Format, Undo, Redo, Syntax };

/// Ctrl + буква letter (латиница, любой регистр; shift — с Shift):
/// X, C, V, A — правка, Z — отмена, Y и Shift+Z — повтор; иначе пусто.
std::optional<EditCommand> edit_shortcut(char letter, bool shift);
/// Подпись команды для игрока.
std::string_view command_label(EditCommand command);
/// Команда доступна: «Вырезать» и «Копировать» — при выделении,
/// «Вставить» — когда в буфере есть текст, отмена и повтор — когда есть
/// что; «Выделить всё», «Форматировать» и синтаксис — всегда (ошибку
/// кода скажет итог).
bool command_enabled(EditCommand command, const TextEdit& edit, bool clipboard_has_text);

/// Итог команды: что положить в буфер обмена; ошибка автоформата —
/// текст не менялся.
struct EditOutcome {
    std::optional<std::string> clipboard;
    std::optional<CodeError> error;
};
/// Команда command над edit; clipboard — текст буфера для «Вставить».
/// Недоступная — ничего не делает.
EditOutcome run_command(EditCommand command, TextEdit& edit, std::string_view clipboard);

/// Контекстное меню окна «Код»: строки по порядку, ширина и высота
/// строки — в логических пикселях.
inline constexpr int kEditMenuWidth = 300;
inline constexpr int kEditMenuRow = 22;

struct EditMenuRow {
    EditCommand command = EditCommand::Cut;
    Rect rect;
    bool enabled = false;
};

class EditMenu {
public:
    /// Открыть у точки at в пределах bounds: не влезает правее или ниже —
    /// левее или выше точки, но не за bounds.
    void open(Vec2 at, const Rect& bounds, const TextEdit& edit, bool clipboard_has_text);
    void close() { rows_.clear(); }
    [[nodiscard]] bool is_open() const { return !rows_.empty(); }
    [[nodiscard]] const std::vector<EditMenuRow>& rows() const { return rows_; }
    /// Рамка всех строк; закрыто — пустая.
    [[nodiscard]] Rect frame() const;
    /// Строка под p (подсветка); нет — -1.
    [[nodiscard]] int row_at(Vec2 p) const;
    /// Щелчок p: по доступной строке — её команда, меню закрыто; мимо
    /// меню — закрыто, пусто; по недоступной — открыто, пусто.
    std::optional<EditCommand> click(Vec2 p);

private:
    std::vector<EditMenuRow> rows_;
};

}  // namespace aim::core
