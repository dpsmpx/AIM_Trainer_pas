#pragma once

// Окна «Опции», «Этапы» и «О сценарии» «Конструктора» (D-110) без окна —
// из нынешнего редактора сценария: строки во всю ширину окна, лишние —
// прокруткой колёсиком. Правка — сценарием вкладки через Studio::apply:
// сразу в профиле, отмена — по вкладке; подряд в одной строке — одной
// правкой. Правимые этап и вариант — общие для окон: «Этапы» их выбирает
// вкладками, «Опции» правят опции варианта. «Опции» — строки замера
// (shown_rows) и заготовки (D-92); «Этапы» — вкладки этапов и вариантов с
// «+», условие, попытки, «Усложнять», сдвиг и удаление (StageRow); «О
// сценарии» — имя, описание, сложность, метки, автор, версия (D-102).
// Поля набираются, как в редакторе: в конец, Backspace — знак назад,
// Enter и Tab — следующее поле, Esc — выйти из поля; поле — как набрано (с
// пробелом на конце), в сценарий — очищенным. Рисует программа по view.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/dock.h"
#include "core/flow.h"
#include "core/layout.h"
#include "core/measure.h"
#include "core/scenarios.h"
#include "core/studio.h"
#include "core/target.h"
#include "core/wrap.h"

namespace aim::core {

/// Строка окна, поля и кнопки «−»/«+» — логические px.
inline constexpr int kPaneRowH = 26;
inline constexpr int kPaneGap = 3;
inline constexpr int kPanePad = 6;
inline constexpr int kPaneStep = 22;
inline constexpr int kPaneValue = 90;
inline constexpr int kPaneTab = 24;  ///< вкладка этапа и варианта, не шире
/// Описание — в столько строк окна.
inline constexpr int kDescriptionRows = 3;

/// Строка окна: рамка, «−» и «+».
struct PaneRow {
    Rect box;
    Rect minus;
    Rect plus;
};
/// Строка slot окна content, первая — с top: рамка во всю ширину, справа —
/// «−», значение и «+».
PaneRow pane_row(const Rect& content, int top, int slot);
/// Строк, что помещаются от top до низа content (хотя бы одна).
int fitting_rows(const Rect& content, int top);

struct OptionsView {
    Rect presets;  ///< «Заготовки: …» — щелчок открывает список
    std::vector<std::pair<OptionRow, PaneRow>> rows;  ///< видимые
    /// Открытый список заготовок — видимые: номер и место.
    std::vector<std::pair<int, Rect>> preset_items;
    int total = 0;  ///< строк всего
    int scroll = 0;
};

struct StagesView {
    Rect stage_label;
    std::vector<Rect> stage_tabs;  ///< по этапам; ещё можно добавить — последняя «+»
    Rect variant_label;
    std::vector<Rect> variant_tabs;
    std::vector<std::pair<StageRow, PaneRow>> rows;
    int total = 0;
    int scroll = 0;
};

/// Поле «О сценарии».
enum class AboutLine : std::uint8_t { Name, Description, Difficulty, Tags, Author, Version };
inline constexpr int kAboutLines = 6;

struct AboutView {
    std::vector<std::pair<AboutLine, Rect>> lines;  ///< видимые
    int total = kAboutLines;
    int scroll = 0;
};

class StudioPanes {
public:
    /// Правимые этап и вариант (с 0).
    [[nodiscard]] int stage() const { return stage_; }
    [[nodiscard]] int variant() const { return variant_; }
    /// Они же — в границах сценария s (до sync он мог смениться).
    [[nodiscard]] int stage_in(const StudioState& s) const;
    [[nodiscard]] int variant_in(const StudioState& s) const;
    /// Сценарий вкладки мог смениться (отмена, код, другое окно): этап и
    /// вариант — в его границах; поля «О сценарии» — заново, если сценарий
    /// не тот, что они видели.
    void sync(const Studio& studio);
    /// Другая вкладка: первый этап и вариант, поля — заново, прокрутка — с
    /// начала, список заготовок закрыт.
    void reset();

    [[nodiscard]] OptionsView options_view(const Rect& content, const Studio& studio) const;
    [[nodiscard]] StagesView stages_view(const Rect& content, const Studio& studio,
                                         const Measure& measure) const;
    [[nodiscard]] AboutView about_view(const Rect& content) const;
    /// Список заготовок открыт; отмеченные — по порядку отметки (D-92).
    [[nodiscard]] bool presets_open() const { return presets_open_; }
    /// Esc при открытом списке — закрыть только его (D-92).
    void close_presets() { presets_open_ = false; }
    [[nodiscard]] const std::vector<int>& preset_marks() const { return marks_; }

    /// Щелчок p в окне w (место содержимого content).
    void click(DockWindow w, Studio& studio, Vec2 p, const Rect& content, const Measure& measure);
    /// Колёсико над окном w: строка на щелчок; список заготовок — свой.
    void wheel(DockWindow w, const Studio& studio, int notches, const Rect& content,
               const Measure& measure);

    // ---- «О сценарии»: набор ----

    /// Поле, куда идёт набор; нет — пусто.
    [[nodiscard]] std::optional<AboutLine> typing() const { return typing_; }
    /// Поле как набрано: имя, описание, метки, автор; прочие — пусто.
    [[nodiscard]] const std::string& field(AboutLine line) const;
    void text(Studio& studio, const TextInput& text);
    /// Клавиша при наборе: Backspace, Enter и Tab (следующее поле), Esc
    /// (выйти из поля); прочие — не его, false.
    bool key(Studio& studio, const KeyInput& key);
    /// Фокус ушёл из окна: набора нет, поля — как в сценарии.
    void leave_field();

private:
    void click_options(Studio& studio, Vec2 p, const Rect& content);
    void click_stages(Studio& studio, Vec2 p, const Rect& content, const Measure& measure);
    void click_about(Studio& studio, Vec2 p, const Rect& content);
    void toggle_preset(Studio& studio, int index);
    /// Поле набора — в сценарий, очищенным.
    void commit_field(Studio& studio);
    [[nodiscard]] std::string* field_text(AboutLine line);
    /// Отметка заготовки, равной варианту (D-92), — сразу.
    void mark_variant(const Studio& studio);

    int stage_ = 0;
    int variant_ = 0;
    // Прокрутка «Опций», «Этапов», «О сценарии» и списка заготовок.
    std::array<int, 4> scroll_{};
    bool presets_open_ = false;
    std::vector<int> marks_;
    std::optional<AboutLine> typing_;
    std::string name_;
    std::string description_;
    std::string tags_;
    std::string author_;
    std::string none_;
    std::optional<StudioState> seen_;  // сценарий, который видят поля
};

}  // namespace aim::core
