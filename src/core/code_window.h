#pragma once

// Окно «Код» «Конструктора» (D-110, D-111) без окна: код вкладки
// (core/studio.h) моноширинным шрифтом — номера строк, текст с прокруткой
// к курсору; сверху — кнопки «+ этап», «+ вариант», «+ условие»,
// «+ усложнять» и «Форматировать»; внизу — ошибка кода со строкой и
// столбцом. Ввод: щелчок — курсор (двойной — слово, тройной — строка),
// перетаскивание — выделение, правая кнопка — контекстное меню
// (core/edit_menu.h), колёсико — прокрутка; клавиши — движение и правка
// (core/text_edit.h), Ctrl + буква — команды, Ctrl+Z / Ctrl+Y — отмена и
// повтор правок текста. Подсказки ключей и значений (core/code_assist.h) —
// при наборе и по Ctrl+Space: ↑/↓ — выбрать, Enter и Tab — вставить, Esc —
// закрыть. Каждая правка — Studio::code_changed: код без ошибки применён.
// Вставка из буфера переформатирует код, если в нём нет ошибки (D-111).
// Буфер обмена и мера шрифта — у программы.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/code_assist.h"
#include "core/edit_menu.h"
#include "core/flow.h"
#include "core/layout.h"
#include "core/studio.h"
#include "core/target.h"
#include "core/time.h"
#include "core/wrap.h"

namespace aim::core {

/// Мера моноширинного шрифта кода: ширина знака и высота строки,
/// логические px.
struct CodeMetrics {
    double char_width = 7.0;
    int line_height = 16;
};

/// Буфер обмена — у программы (platform/clipboard.h).
struct Clipboard {
    std::function<std::string()> text;
    std::function<void(std::string_view)> set_text;
};

/// Syntax — «Синтаксис для ИИ» (D-111): описание языка для нейросети — в
/// буфер обмена.
enum class CodeButton : std::uint8_t { Stage, Variant, Condition, Ramp, Format, Syntax };
inline constexpr int kCodeButtons = 6;
/// Подпись кнопки для игрока.
std::string_view code_button_label(CodeButton b);

/// Полоса кнопок, поля номеров строк, подсказки, колёсико, двойной щелчок.
inline constexpr int kCodeBar = 26;
inline constexpr int kCodePad = 6;
inline constexpr int kCodeHintRows = 8;
inline constexpr int kCodeHintWidth = 340;
inline constexpr int kCodeWheelLines = 3;
inline constexpr Nanoseconds kDoubleClick = ms(400);

/// Окно «Код» в месте содержимого: кнопки (не поместились — их нет),
/// номера строк, текст, ошибка внизу (нет ошибки — пусто); строк и
/// столбцов текста на виду.
struct CodeLayout {
    std::vector<std::pair<CodeButton, Rect>> buttons;
    Rect gutter;
    Rect text;
    Rect error;
    int rows = 1;
    int columns = 1;
};

/// Видимый кусок строки кода: столбец от начала строки, текст, род.
struct CodeRun {
    int column = 0;
    std::string text;
    CodeToken token = CodeToken::Punct;

    friend bool operator==(const CodeRun&, const CodeRun&) = default;
};
/// Куски строки line, что видны в столбцах [first, first + count): по
/// подсветке (highlight_line), обрезаны по знакам UTF-8.
std::vector<CodeRun> code_runs(std::string_view line, int first, int count);

class CodeWindow {
public:
    void set_metrics(CodeMetrics m) { metrics_ = m; }
    [[nodiscard]] const CodeMetrics& metrics() const { return metrics_; }
    void set_clipboard(Clipboard c) { clipboard_ = std::move(c); }
    /// Синтаксис для ИИ положен в буфер (кнопкой или из меню) — с прошлого
    /// вопроса: игроку — уведомление.
    bool take_syntax_copied() { return std::exchange(syntax_copied_, false); }

    /// Окно в месте content: кнопки по ширине подписи (measure).
    [[nodiscard]] CodeLayout layout(const Rect& content, const Studio& studio,
                                    const Measure& measure) const;
    /// Первая видимая строка и столбец.
    [[nodiscard]] int scroll_line() const { return scroll_line_; }
    [[nodiscard]] int scroll_column() const { return scroll_column_; }
    /// Место байта at на экране: левый верх знака (строка не на виду — за
    /// краем текста).
    [[nodiscard]] Vec2 place_of(const TextEdit& edit, const CodeLayout& l, std::size_t at) const;

    /// Подсказки (core/code_assist.h): открыты, какие, выбранная; места
    /// видимых строк — у курсора, по порядку с первой видимой.
    [[nodiscard]] bool hints_open() const { return !hints_.empty(); }
    [[nodiscard]] const std::vector<CodeHint>& hints() const { return hints_; }
    [[nodiscard]] int hint() const { return hint_; }
    [[nodiscard]] int hint_scroll() const { return hint_scroll_; }
    [[nodiscard]] std::vector<Rect> hint_rows(const Rect& content, const Studio& studio,
                                              const Measure& measure) const;
    [[nodiscard]] const EditMenu& menu() const { return menu_; }

    /// Другая вкладка или окно открыто заново: подсказки и меню закрыты,
    /// прокрутка — с начала.
    void reset();

    /// Щелчок в месте content: ЛКМ — кнопка или курсор (двойной — слово,
    /// тройной — строка, Shift — выделение до него), ПКМ — контекстное меню.
    void click(Studio& studio, const ClickInput& click, const Rect& content,
               const Measure& measure);
    /// Курсор при зажатой ЛКМ после щелчка в тексте — выделение до него.
    void drag(Studio& studio, Vec2 cursor, bool left_held, const Rect& content,
              const Measure& measure);
    [[nodiscard]] bool selecting() const { return selecting_; }
    /// Клавиша окну с фокусом; не его (Esc без подсказок и меню) — false.
    bool key(Studio& studio, const KeyInput& key, const Rect& content, const Measure& measure);
    /// Набранный текст — на место выделения; подсказки — по набранному.
    void text(Studio& studio, const TextInput& text, const Rect& content, const Measure& measure);
    /// Колёсико: kCodeWheelLines строк на щелчок.
    void wheel(const Studio& studio, const WheelInput& wheel, const Rect& content,
               const Measure& measure);

private:
    /// Байт текста под точкой p.
    [[nodiscard]] std::size_t offset_at(const TextEdit& edit, const CodeLayout& l, Vec2 p) const;
    /// Текст правили: код — вкладке, подсказки — заново (открыты), курсор —
    /// на виду.
    void changed(Studio& studio, const CodeLayout& l, bool keep_hints);
    /// Прокрутка — чтобы курсор был на виду.
    void show_caret(const TextEdit& edit, const CodeLayout& l);
    void open_hints(const TextEdit& edit);
    void close_hints();
    void pick_hint(int index);
    void insert_hint(Studio& studio, const CodeLayout& l);
    /// Команда правки над кодом: буфер — у программы; «Вставить»
    /// переформатирует код без ошибки (D-111).
    void run(Studio& studio, EditCommand command, const CodeLayout& l);
    void snippet(Studio& studio, CodeButton button, const CodeLayout& l);
    /// Прокрутка на lines строк в границах текста.
    void scroll_by(const TextEdit& edit, const CodeLayout& l, int lines);

    CodeMetrics metrics_;
    Clipboard clipboard_;
    bool syntax_copied_ = false;
    int scroll_line_ = 0;
    int scroll_column_ = 0;
    std::vector<CodeHint> hints_;
    int hint_ = 0;
    int hint_scroll_ = 0;
    EditMenu menu_;
    bool selecting_ = false;  // ЛКМ зажата после щелчка в тексте
    // Повторный щелчок — двойной и тройной: когда и где был прошлый.
    Nanoseconds last_click_ = 0;
    Vec2 last_point_;
    int clicks_ = 0;
};

}  // namespace aim::core
