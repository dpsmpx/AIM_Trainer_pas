#pragma once

// Текст в окне «Код» (D-110, D-111) — правка без окна и SDL: курсор и
// выделение, ввод, отмена и повтор, автоотступ, парные скобки и кавычки.
// Курсор и край выделения — байты текста на границах знаков UTF-8;
// столбец — в знаках (шрифт кода моноширинный: столбец × ширина знака —
// это делает программа). Перевод строки внутри — только «\n». Буфер
// обмена — у программы: здесь — что вырезать и что вставить. Что текст
// значит (подсказки, заготовки, подсветка) — core/code_assist.h.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace aim::core {

/// Отступ — пробелами, ступень — столько.
inline constexpr int kIndentWidth = 2;
/// Правок в истории отмены — не больше: старые забываются.
inline constexpr int kMaxUndo = 500;

/// Строка и столбец (с 0; столбец — в знаках UTF-8).
struct LineColumn {
    int line = 0;
    int column = 0;

    friend bool operator==(const LineColumn&, const LineColumn&) = default;
};

/// Куда двинуть курсор.
enum class Motion : std::uint8_t {
    Left,
    Right,
    Up,
    Down,
    WordLeft,   ///< Ctrl+←: к началу слова
    WordRight,  ///< Ctrl+→: за конец слова
    Home,  ///< к первому непробельному знаку строки, оттуда — к началу
    End,
    PageUp,
    PageDown,
    DocStart,  ///< Ctrl+Home
    DocEnd,    ///< Ctrl+End
};

class TextEdit {
public:
    explicit TextEdit(std::string_view text = {});

    /// Новый текст: курсор — в начало, история отмены — пуста.
    void reset(std::string_view text);

    [[nodiscard]] const std::string& text() const { return text_; }
    /// Растёт с каждой правкой текста (и отменой): программа проверяет
    /// код заново, когда он сменился.
    [[nodiscard]] std::uint64_t revision() const { return revision_; }

    // ---- Курсор и выделение ----
    [[nodiscard]] std::size_t caret() const { return caret_; }
    /// Второй край выделения; без выделения — где курсор.
    [[nodiscard]] std::size_t anchor() const { return anchor_; }
    [[nodiscard]] bool has_selection() const { return caret_ != anchor_; }
    /// Выделение по порядку: начало, конец.
    [[nodiscard]] std::pair<std::size_t, std::size_t> selection() const;
    [[nodiscard]] std::string selected() const;

    // ---- Строки ----
    [[nodiscard]] int line_count() const { return static_cast<int>(starts_.size()); }
    /// Строка line без перевода строки; вне — пусто.
    [[nodiscard]] std::string_view line(int line) const;
    [[nodiscard]] LineColumn position(std::size_t at) const;
    /// Байт на строке line и столбце column — к ближайшему в тексте.
    [[nodiscard]] std::size_t offset(LineColumn p) const;

    // ---- Движение ----
    /// Курсор на motion; extend — выделение растёт (Shift), иначе
    /// снимается (←/→ при выделении — к его краю). page — строк на
    /// страницу.
    void move(Motion motion, bool extend, int page = 20);
    /// Курсор в at (щелчок, перетаскивание): extend — выделение до него.
    void place(std::size_t at, bool extend);
    /// Двойной щелчок: слово под at; пробелы — их ряд.
    void select_word(std::size_t at);
    /// Тройной щелчок: строка под at с её переводом.
    void select_line(std::size_t at);
    void select_all();
    /// Выделение от from до to; курсор — в to.
    void select(std::size_t from, std::size_t to);

    // ---- Правка ----
    /// Набранный текст вместо выделения. Один знак «{», «[» или «"» —
    /// с парой (выделение — в неё, внутри строки «"» — без пары); «}»,
    /// «]» или «"» перед таким же — шаг через него; «}» и «]» в начале
    /// строки — отступ на ступень меньше. Управляющие знаки — мимо.
    void type(std::string_view text);
    /// Enter: новая строка с отступом текущей; после «{» или «[» — на
    /// ступень глубже, а между ними — ещё строка для закрывающей.
    void enter();
    /// Tab: при выделении строк или с Shift — их отступ на ступень (Shift
    /// — меньше); иначе — пробелы до следующей ступени.
    void tab(bool shift);
    /// Backspace: выделение; пустая пара «{}», «[]», «""» — целиком; в
    /// отступе — до прежней ступени; иначе знак (word — слово).
    void backspace(bool word = false);
    /// Delete: выделение или знак за курсором (word — до конца слова).
    void erase(bool word = false);
    /// Ctrl+X: выделение — прочь и в ответ; без выделения — пусто.
    std::string cut();
    /// Вставка из буфера: «\r\n» и «\r» — «\n», табуляция — пробелы
    /// ступени, прочие управляющие знаки — мимо.
    void paste(std::string_view text);
    /// Весь текст — другим (автоформат, заготовка) одной правкой: отмена
    /// возвращает прежний; курсор — в caret.
    void replace_all(std::string_view text, std::size_t caret);

    // ---- Отмена ----
    [[nodiscard]] bool can_undo() const { return done_ > 0; }
    [[nodiscard]] bool can_redo() const { return done_ < history_.size(); }
    /// Ctrl+Z: последняя правка — назад; набор подряд — одной правкой.
    bool undo();
    /// Ctrl+Y, Ctrl+Shift+Z.
    bool redo();

private:
    // Правка: в at убрано removed, вставлено inserted; курсор до и после.
    struct Edit {
        std::size_t at = 0;
        std::string removed;
        std::string inserted;
        std::size_t caret_before = 0;
        std::size_t anchor_before = 0;
        std::size_t caret_after = 0;
        bool typing = false;  // набор знака: подряд — одной правкой
    };

    // Заменить [from, to) на inserted, курсор — в caret; в историю.
    void change(std::size_t from, std::size_t to, std::string_view inserted, std::size_t caret,
                bool typing = false);
    void apply(std::size_t at, std::size_t remove, std::string_view insert);
    void reindex();
    // Куда ведёт motion; у ↑ и ↓ — запомнить столбец.
    std::size_t target(Motion motion, bool extend, int page);
    void set_caret(std::size_t at, bool extend);
    void erase_selection();
    // Начало строки байта at и строка целиком.
    [[nodiscard]] int line_of(std::size_t at) const;
    [[nodiscard]] std::size_t line_start(int line) const;
    [[nodiscard]] std::size_t line_end(int line) const;
    // Знак до и после at; нет — 0.
    [[nodiscard]] char before(std::size_t at) const;
    [[nodiscard]] char after(std::size_t at) const;
    [[nodiscard]] bool inside_string(std::size_t at) const;

    std::string text_;
    std::vector<std::size_t> starts_;  // начала строк
    std::size_t caret_ = 0;
    std::size_t anchor_ = 0;
    int goal_ = -1;  // столбец, к которому тянутся ↑ и ↓; -1 — от курсора
    std::uint64_t revision_ = 0;
    std::vector<Edit> history_;
    std::size_t done_ = 0;  // правок до этой — сделаны; дальше — для повтора
    bool merge_ = false;  // следующий набор может слиться с последней правкой
};

}  // namespace aim::core
