#pragma once

// Раскладка окон «Конструктора» (D-110): восемь стандартных окон в трёх
// столбцах; между столбцами и между окнами столбца — разделители, их
// тянут мышью, окно не уже и не ниже минимума; окно не закрывается, а
// сворачивается в ярлык полосы внизу — щелчок по ярлыку возвращает его
// на место. Раскладка — у компьютера, в aim_trainer.ini (как окно
// программы, D-53); «Раскладка по умолчанию» — default_dock_layout.
// Без окна: место — логические пиксели (D-50), ширину подписи меряет
// программа (Measure, core/wrap.h); рисует — она же.
//
// По умолчанию (решение сессии, D-110 — обратимо): слева — «Сценарии»
// и «Предустановленные», посередине — «Опции», «Этапы», «О сценарии»,
// справа — «Код», «Предпросмотр», «Нейросеть».

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/layout.h"
#include "core/target.h"
#include "core/wrap.h"

namespace aim::core {

enum class DockWindow : std::uint8_t {
    Scenarios,
    Presets,
    Options,
    Stages,
    About,
    Code,
    Preview,
    Ai,
};
inline constexpr int kDockWindows = 8;
inline constexpr int kDockColumns = 3;

/// Ключ окна в aim_trainer.ini («scenarios», «presets»…) и обратно.
std::string_view dock_key(DockWindow w);
std::optional<DockWindow> parse_dock_key(std::string_view key);
/// Заголовок окна для игрока.
std::string_view dock_title(DockWindow w);
/// Столбец окна (с 0) — постоянный.
int dock_column(DockWindow w);

/// Толщина разделителя, полоса заголовка окна и ярлыков, минимумы — в
/// логических пикселях.
inline constexpr int kDockGap = 4;
inline constexpr int kDockTitle = 16;
inline constexpr int kDockLabelStrip = 16;
inline constexpr int kDockMinWidth = 120;
inline constexpr int kDockMinHeight = 48;
/// Доли — целые: столбца в ширине, окна в высоте столбца; чем больше,
/// тем шире (выше). Границы — для файла.
inline constexpr int kDockMaxWeight = 10'000;

/// Раскладка: доли столбцов и окон (окно — в своём столбце), свёрнутые.
struct DockLayout {
    std::array<int, kDockColumns> columns{};
    std::array<int, kDockWindows> heights{};
    std::array<bool, kDockWindows> collapsed{};

    friend bool operator==(const DockLayout&, const DockLayout&) = default;
};
DockLayout default_dock_layout();

/// Окно на экране: рамка, заголовок, «—» (свернуть) и место содержимого.
struct DockPane {
    DockWindow window = DockWindow::Scenarios;
    Rect frame;
    Rect title;
    Rect collapse;
    Rect content;

    friend bool operator==(const DockPane&, const DockPane&) = default;
};
/// Разделитель: между столбцом index и следующим видимым (Column) или
/// между окном window и следующим видимым в его столбце (Row).
struct DockSplitter {
    enum class Kind : std::uint8_t { Column, Row } kind = Kind::Column;
    int index = 0;  ///< столбец; у Row — номер окна (DockWindow)
    Rect rect;
};
/// Ярлык свёрнутого окна.
struct DockLabel {
    DockWindow window = DockWindow::Scenarios;
    Rect rect;
};
struct DockView {
    std::vector<DockPane> panes;
    std::vector<DockSplitter> splitters;
    std::vector<DockLabel> labels;
};

/// Что под точкой.
struct DockHit {
    enum class Kind : std::uint8_t { None, Pane, Collapse, Label, Splitter } kind = Kind::None;
    DockWindow window = DockWindow::Scenarios;
    DockSplitter splitter;
};

class Dock {
public:
    explicit Dock(DockLayout layout = default_dock_layout()) : layout_(layout) {}

    [[nodiscard]] const DockLayout& layout() const { return layout_; }
    /// «Раскладка по умолчанию»: доли по умолчанию, всё развёрнуто.
    void reset() {
        layout_ = default_dock_layout();
        drag_.reset();
    }

    /// Окна в area: видимые столбцы — по долям, не уже kDockMinWidth (если
    /// места хватает); окна столбца — так же по высоте; есть свёрнутые —
    /// внизу полоса ярлыков. Все окна столбца свёрнуты — столбца нет.
    [[nodiscard]] DockView view(const Rect& area, const Measure& measure) const;
    [[nodiscard]] DockHit hit(Vec2 p, const Rect& area, const Measure& measure) const;

    void collapse(DockWindow w);
    void expand(DockWindow w);
    [[nodiscard]] bool collapsed(DockWindow w) const {
        return layout_.collapsed.at(static_cast<std::size_t>(w));
    }

    /// Нажатие p: «—» — окно свёрнуто; ярлык — развёрнуто; разделитель —
    /// его тянут, пока не отпустят. Возвращает, что было под точкой.
    DockHit press(Vec2 p, const Rect& area, const Measure& measure);
    /// Курсор p при зажатой кнопке: тянется разделитель — доли двух
    /// соседей меняются, оба — не меньше минимума.
    void drag(Vec2 p);
    void release() { drag_.reset(); }
    [[nodiscard]] bool dragging() const { return drag_.has_value(); }

private:
    struct Drag {
        DockSplitter::Kind kind = DockSplitter::Kind::Column;
        int first = 0;     // столбец или окно слева (сверху)
        int second = 0;    // справа (снизу)
        double start = 0;  // где нажали: x или y
        int first_px = 0;  // их размеры в пикселях при нажатии
        int second_px = 0;
        int first_weight = 0;  // и доли
        int second_weight = 0;
    };

    DockLayout layout_;
    std::optional<Drag> drag_;
};

// ---- Файл ----

/// Раскладка строками aim_trainer.ini: DockColumns, DockHeights,
/// DockCollapsed — ключ и значение.
std::vector<std::pair<std::string, std::string>> dock_lines(const DockLayout& layout);
/// Раскладка из значений ключей: доли — все и в границах, иначе пусто (по
/// умолчанию); свёрнутые — незнакомые слова мимо.
std::optional<DockLayout> parse_dock(std::string_view columns, std::string_view heights,
                                     std::string_view collapsed);

}  // namespace aim::core
