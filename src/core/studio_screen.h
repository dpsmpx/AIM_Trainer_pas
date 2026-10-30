#pragma once

// Экран «Конструктора» без окна (D-110): во всё окно — поле, как у замера
// (D-52). Сверху — полоса вкладок открытых сценариев (компактные ярлыки с
// «×») и кнопки «Начать», «Раскладка по умолчанию», «В меню»; ниже —
// окна по раскладке (core/dock.h). Щелчок — окну под курсором, оно же —
// с фокусом: клавиши — ему. Ctrl+Z / Ctrl+Y (и Ctrl+Shift+Z) — отмена и
// повтор вкладки (core/studio.h); `Esc` и «В меню» — к меню. Раскладка —
// у компьютера (aim_trainer.ini, D-110): изменилась — SaveDock. Что внутри
// окон «Код» — core/code_window.h, «Опции», «Этапы» и «О сценарии» —
// core/studio_panes.h: щелчок и колёсико над окном — ему, клавиши и текст —
// окну «Код» с фокусом или полю «О сценарии», куда идёт набор; что в
// прочих окнах — следующие шаги. Рисует программа по view.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/code_window.h"
#include "core/dock.h"
#include "core/flow.h"
#include "core/layout.h"
#include "core/profile.h"
#include "core/studio.h"
#include "core/studio_lists.h"
#include "core/studio_panes.h"
#include "core/target.h"
#include "core/wrap.h"

namespace aim::core {

/// Полоса вкладок и кнопок сверху; ярлык вкладки — по ширине имени, не
/// уже и не шире этих; «×» — справа в ярлыке. Не помещаются — все уже
/// поровну, но не уже kStudioTabNarrow; и так не помещаются — видны те, что
/// вокруг выбранной.
inline constexpr int kStudioBar = 28;
inline constexpr int kStudioTabMin = 56;
inline constexpr int kStudioTabMax = 180;
inline constexpr int kStudioTabPad = 8;
inline constexpr int kStudioClose = 16;
inline constexpr int kStudioGap = 3;
inline constexpr int kStudioTabNarrow = kStudioClose + 2 * kStudioTabPad;

enum class StudioButton : std::uint8_t { Start, DefaultLayout, Menu };
inline constexpr int kStudioButtons = 3;
/// Подпись кнопки для игрока.
std::string_view studio_button_label(StudioButton b);

struct StudioTabView {
    int tab = 0;
    Rect rect;
    Rect close;  ///< «×» — закрыть вкладку
};
struct StudioButtonView {
    StudioButton button = StudioButton::Start;
    Rect rect;
};
/// Экран: вкладки, кнопки и окна.
struct StudioView {
    std::vector<StudioTabView> tabs;
    std::vector<StudioButtonView> buttons;
    Rect dock_area;
    DockView dock;
};

/// Раскладка изменилась (свернули, вернули, потянули, «по умолчанию») —
/// записать её в aim_trainer.ini.
struct SaveDock {
    DockLayout layout;
};
/// Синтаксис для ИИ — в буфере обмена (D-111): сказать игроку.
struct SyntaxCopied {};
using StudioScreenRequest =
    std::variant<SaveProfile, ScenarioChanged, ScenarioDeleted, SaveDock, SyntaxCopied>;

/// Что сделал ввод: ничего, «Начать» — замер сценария вкладки, закрыть
/// экран — к меню; «Новый» в «Сценариях» — мастер (D-101), «Загрузить» —
/// диалог файла .dpaim, «Экспорт» — файл выбранного своего (lists().selected()).
enum class StudioAction : std::uint8_t { None, Start, Close, Wizard, Import, Export };

class StudioScreen {
public:
    explicit StudioScreen(Profile& profile) : studio_(profile) {}

    [[nodiscard]] Studio& studio() { return studio_; }
    [[nodiscard]] const Studio& studio() const { return studio_; }
    [[nodiscard]] const Dock& dock() const { return dock_; }
    /// Раскладка из aim_trainer.ini; не было — по умолчанию.
    void set_layout(const DockLayout& layout) { dock_ = Dock(layout); }
    /// Ширина подписи — у программы (шрифт); без неё — по знакам.
    void set_measure(Measure measure) { measure_ = std::move(measure); }
    [[nodiscard]] Measure measure() const;
    /// Окно программы — поле в логических пикселях (D-52).
    void set_field(Field field) { area_ = {0, 0, field.w, field.h}; }
    [[nodiscard]] const Rect& area() const { return area_; }
    /// Окно «Код»: мера шрифта кода и буфер обмена — у программы.
    void set_code_metrics(CodeMetrics m) { code_.set_metrics(m); }
    void set_clipboard(Clipboard c) { code_.set_clipboard(std::move(c)); }
    [[nodiscard]] const CodeWindow& code() const { return code_; }
    /// Место содержимого окна w; свёрнуто — пусто.
    [[nodiscard]] std::optional<Rect> content_of(DockWindow w) const;
    [[nodiscard]] std::optional<Rect> code_content() const { return content_of(DockWindow::Code); }
    /// Окна «Опции», «Этапы», «О сценарии»: правимые этап и вариант, поля.
    [[nodiscard]] const StudioPanes& panes() const { return panes_; }
    /// Окна «Сценарии» и «Предустановленные»: выбранные.
    [[nodiscard]] const StudioLists& lists() const { return lists_; }
    [[nodiscard]] StudioLists& lists() { return lists_; }
    /// Фокус — на окне «Код» вкладки или набор в поле «О сценарии»:
    /// программа включает ввод текста.
    [[nodiscard]] bool wants_text() const;
    /// Место вида нейросети в окне «Нейросеть» (D-98, core/ai_panel.h): оно
    /// свёрнуто или меньше kAiMinW × kAiMinH — пусто.
    [[nodiscard]] std::optional<Rect> ai_area() const;
    /// Опции показа окна «Предпросмотр» (D-101): с фокусом на
    /// «Предустановленных» — первый этап выбранной записи, иначе — правимый
    /// вариант вкладки; нет ни того, ни другого — пусто.
    [[nodiscard]] std::optional<MeasureOptions> preview_options() const;
    /// Фокус — окну w (щелчок по окну, которое ведёт меню: «Нейросеть»).
    void focus_window(DockWindow w);
    /// Окно w — на виду (свёрнуто — развернуть) и с фокусом: «+ Из
    /// каталога» — «Предустановленные».
    void show(DockWindow w);

    /// Подпись вкладки tab — имя её сценария для игрока.
    [[nodiscard]] std::string tab_title(int tab) const;
    [[nodiscard]] StudioView view() const;
    /// Окно с фокусом (щёлкнули последним); нет — пусто.
    [[nodiscard]] std::optional<DockWindow> focus() const { return focus_; }

    /// Экран открыт: фокуса нет, разделитель не тянется.
    void enter();
    /// Щелчок: ЛКМ — по вкладке (выбрать, «×» — закрыть), кнопке, окну
    /// или раскладке; прочие кнопки мыши — пока ничего.
    StudioAction click(const ClickInput& click);
    /// Курсор при зажатой (left_held) или отпущенной ЛКМ: разделитель
    /// тянется, пока её не отпустят.
    void drag(Vec2 cursor, bool left_held);
    [[nodiscard]] bool dragging() const { return dock_.dragging(); }
    StudioAction key(const KeyInput& key);
    /// Набранный текст — окну «Код» с фокусом.
    void text(const TextInput& text);
    /// Колёсико — окну под курсором (drag запоминает курсор).
    void wheel(const WheelInput& wheel);

    std::vector<StudioScreenRequest> take_requests();

private:
    // После ввода окна сверяются со сценарием: его могли сменить отмена,
    // код, другое окно.
    struct Synced {
        StudioScreen& screen;
        explicit Synced(StudioScreen& s) : screen(s) {}
        Synced(const Synced&) = delete;
        Synced& operator=(const Synced&) = delete;
        Synced(Synced&&) = delete;
        Synced& operator=(Synced&&) = delete;
        ~Synced() {
            screen.panes_.sync(screen.studio_);
            screen.lists_.sync(screen.studio_);
        }
    };

    [[nodiscard]] Rect dock_area() const;
    [[nodiscard]] int width_of(std::string_view text) const;
    /// Раскладка сменилась — SaveDock.
    void layout_changed(const DockLayout& before);

    Studio studio_;
    Dock dock_;
    CodeWindow code_;
    StudioPanes panes_;
    StudioLists lists_;
    Vec2 cursor_;
    Measure measure_;
    Rect area_{0, 0, kWindowWidth, kWindowHeight};
    std::optional<DockWindow> focus_;
    DockLayout pressed_;  // раскладка, когда начали тянуть разделитель
    std::vector<StudioScreenRequest> requests_;
};

}  // namespace aim::core
