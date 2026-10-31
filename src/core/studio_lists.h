#pragma once

// Окна «Сценарии» и «Предустановленные» «Конструктора» (D-110) без окна.
// «Сценарии» — свои сценарии профиля списком: щелчок выбирает, щелчок по
// выбранному — открывает его вкладкой (D-70); кнопки «Открыть», «Новый»
// (мастер D-101 — новым сценарием во вкладке), «Загрузить» (.dpaim, D-111),
// «Закрепить»/«Открепить» (D-109), «Экспорт» и «Удалить» — со вторым
// щелчком «Точно удалить?». «Предустановленные» — каталог (D-105):
// фильтр над списком, как у меню (D-102), записи списком, у выбранной —
// описание внизу; «Копировать к себе» — свой сценарий новой вкладкой,
// «Закрепить»/«Открепить». Кнопки — по
// ширине подписи, не помещаются в строку — следующей строкой; список —
// строками окна с прокруткой. Правка — через Studio; мастер, «Загрузить»
// и «Экспорт» — делу меню и программы (ListAction). Рисует программа по view.

#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

#include "core/dock.h"
#include "core/layout.h"
#include "core/scenarios.h"
#include "core/studio.h"
#include "core/target.h"
#include "core/wrap.h"

namespace aim::core {

enum class ListButton : std::uint8_t {
    // «Сценарии»
    Open,
    New,
    Load,
    Pin,
    Export,
    Delete,
    // «Предустановленные»
    Copy,
    PinPreset,
};
/// Подпись кнопки: закреплён — «Открепить»; удаление ждёт второго
/// щелчка — «Точно удалить?».
std::string_view list_button_label(ListButton b, bool pinned, bool armed);

/// Строка списка: номер — индекс своего в профиле или запись каталога.
struct ListRow {
    int item = 0;
    Rect rect;
};
struct ListView {
    std::vector<std::pair<ListButton, Rect>> buttons;
    Rect filter;  ///< «Предустановленные»: фильтр над списком; иначе — пусто
    std::vector<ListRow> rows;  ///< видимые
    Rect description;  ///< «Предустановленные»: описание выбранной; иначе — пусто
    int total = 0;     ///< строк списка — подходящих фильтру
    int all = 0;       ///< записей всего
    int scroll = 0;
};

/// Что щелчок поручает меню и программе.
enum class ListAction : std::uint8_t { None, Wizard, Import, Export };

class StudioLists {
public:
    /// Выбранный свой — номер (Scenario::id); своих нет — 0.
    [[nodiscard]] int selected() const { return selected_; }
    /// Выбранная запись каталога; скрытая фильтром — остаётся выбранной.
    [[nodiscard]] int entry() const { return entry_; }
    /// Фильтр «Предустановленных», который действует (live_filter по
    /// предустановленным профиля).
    [[nodiscard]] ListFilter presets_filter(const Studio& studio) const;
    /// «Удалить» ждёт второго щелчка; щелчок мимо «Сценариев» — не ждёт.
    [[nodiscard]] bool delete_armed() const { return armed_; }
    void disarm() { armed_ = false; }

    /// Выбор — в границах: выбранного своего нет — сценарий вкладки или
    /// первый свой.
    void sync(const Studio& studio);
    /// Экран открыт заново: выбран — сценарий вкладки (sync), прокрутка —
    /// с начала, фильтр — «Все», удаление не ждёт.
    void reset();
    /// Запись каталога entry — выбрана и первой видимой строкой
    /// («Открыть в Конструкторе» у предустановленного, D-109).
    void show_entry(int entry);

    [[nodiscard]] ListView scenarios_view(const Rect& content, const Studio& studio,
                                          const Measure& measure) const;
    [[nodiscard]] ListView presets_view(const Rect& content, const Studio& studio,
                                        const Measure& measure) const;

    ListAction click(DockWindow w, Studio& studio, Vec2 p, const Rect& content,
                     const Measure& measure);
    void wheel(DockWindow w, const Studio& studio, int notches, const Rect& content,
               const Measure& measure);

private:
    ListAction click_scenarios(Studio& studio, Vec2 p, const Rect& content, const Measure& measure);
    void click_presets(Studio& studio, Vec2 p, const Rect& content, const Measure& measure);

    int selected_ = 0;
    int entry_ = 0;
    bool armed_ = false;
    int scroll_own_ = 0;
    int scroll_presets_ = 0;
    ListFilter filter_;  // «Предустановленные» (D-105)
};

}  // namespace aim::core
