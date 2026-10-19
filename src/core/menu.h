#pragma once

// Главное меню без окна: выбор набора замера наведением, запуск щелчком по
// кнопке набора или плашке (D-37), «Свой набор» — конструктор со всеми
// опциями замера, кнопки внизу и панели поверх меню, туториал первого
// запуска, переключатель эффектов — щелчок по пустому месту и строка
// настроек (D-47), редактор темы (D-51). Геометрия — core/layout.h.
//
// Файлы меню не трогает: что записать и что прочитать, программа берёт из
// take_requests.

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/flow.h"
#include "core/layout.h"
#include "core/profile.h"
#include "core/theme_editor.h"

namespace aim::core {

enum class Panel : std::uint8_t {
    None,
    Help,
    Settings,
    Records,
    Achievements,
    History,
    Profiles,
    Constructor,  ///< «Свой набор» (D-37)
    ThemeEditor,  ///< редактор темы (D-51)
};

/// Записать профиль: изменились настройки, тема, туториал, набор.
struct SaveProfile {};
/// Открыть другой профиль (1…4).
struct SwitchProfile {
    int number = 1;
};
/// «Экспорт в CSV» в «Истории» (D-33).
struct ExportHistory {};
/// Показать папку сохранений в файловом менеджере (D-33).
struct OpenDataFolder {};
/// Выбрать папку сохранений системным диалогом (D-33).
struct ChooseDataFolder {};
/// Следующая тема по кругу: встроенные, затем темы игрока — их знает
/// программа (D-44).
struct NextTheme {};
/// Другой язык интерфейса (D-54): он один на все профили — его пишет
/// программа.
struct NextLanguage {};
/// Выход из программы: Esc в меню и Enter на плашке «Выйти?» (D-62).
struct Quit {};
/// Реплей лучшего замера набора — щелчок по строке «Рекордов наборов»
/// (D-39); есть ли он — знает программа.
struct PlayReplay {
    MeasureOptions options;
};
/// «Изменить» у темы в настройках: открыть редактор темой из настроек —
/// какая она и куда запишется, знает программа (D-51).
struct EditTheme {};
/// «Сохранить» в редакторе: тема theme с основой base — в файл темы игрока
/// name, и она — тема профиля.
struct SaveTheme {
    std::string name;
    Theme theme;
    std::string base;
};
using MenuRequest =
    std::variant<SaveProfile, SwitchProfile, ExportHistory, OpenDataFolder, ChooseDataFolder,
                 PlayReplay, NextTheme, EditTheme, SaveTheme, NextLanguage, Quit>;

/// Шагов туториала первого запуска.
inline constexpr int kTutorialSteps = 4;

class Menu final : public MenuInput {
public:
    /// profile — профиль игрока (настройки и эффекты меню меняются в нём);
    /// show_tutorial — туториал при запуске: профиль его ещё не видел.
    Menu(Profile& profile, int profile_number, bool show_tutorial);

    /// Меню показано в момент now: кнопки наборов появляются заново.
    void enter(Nanoseconds now);
    /// Курсор над меню: кнопка набора под ним — выбранный набор, если
    /// панелей и туториала нет.
    void hover(Vec2 cursor, Nanoseconds now);
    /// Ползунок справки и ползунок цвета в редакторе темы тянутся, пока
    /// зажата ЛКМ, нажатая на них; left_held — состояние ЛКМ в кадре.
    void drag(Vec2 cursor, bool left_held);

    std::optional<MeasureOptions> click(const ClickInput& click) override;
    void key(const KeyInput& key) override;
    void wheel(const WheelInput& wheel) override;

    /// Профиль сменился (программа открыла другой файл): номер и выбранный
    /// пункт — его.
    void set_profile_number(int number);
    /// Редактор темы — на месте настроек (ответ на EditTheme): правится
    /// theme с основой base, запишется темой name; new_file — файла ещё нет.
    void open_theme_editor(const Theme& theme, std::string base, std::string name, bool new_file);
    [[nodiscard]] const ThemeEditor& theme_editor() const { return editor_; }
    /// Тема из SaveTheme записана: редактор — к настройкам. Не записана —
    /// редактор открыт с правками.
    void theme_saved();

    /// Пункт под курсором или выбранный последним: набор (kPresets) или
    /// kCustomItem.
    [[nodiscard]] int selected_preset() const { return selected_; }
    [[nodiscard]] Panel panel() const { return panel_; }
    [[nodiscard]] bool tutorial_shown() const { return tutorial_; }
    /// Плашка «Выйти из программы?» (D-62): Esc в меню без панелей и
    /// туториала; Enter — выход, Esc или щелчок — обратно в меню.
    [[nodiscard]] bool quit_asked() const { return quit_asked_; }
    [[nodiscard]] int tutorial_step() const { return tutorial_step_; }
    /// Справка: первая видимая строка (0…kHelpMaxScroll).
    [[nodiscard]] int help_scroll() const { return help_scroll_; }
    /// «Рекорды наборов» и «История»: первый видимый набор и замер, свежие
    /// сверху; листаются, как справка.
    [[nodiscard]] int records_scroll() const { return records_scroll_; }
    [[nodiscard]] int history_scroll() const { return history_scroll_; }
    [[nodiscard]] int profile_number() const { return profile_number_; }
    [[nodiscard]] Nanoseconds entered_at() const { return entered_at_; }

    std::vector<MenuRequest> take_requests();

private:
    [[nodiscard]] Nanoseconds since_entered(Nanoseconds t) const;
    void close_tutorial();
    void click_settings(Vec2 p);
    void click_help(Vec2 p);
    void click_records(Vec2 p);
    void click_theme_editor(Vec2 p);
    /// Канал channel цвета — по месту x на его ползунке.
    void set_channel_at(int channel, double x);
    /// Колёсико в редакторе темы: над списком — листать, над ползунком —
    /// канал на notches.
    void wheel_theme_editor(int notches);
    void key_theme_editor(Key key);
    /// Щелчок в конструкторе; «Начать» — опции «Своего набора».
    std::optional<MeasureOptions> click_constructor(Vec2 p);
    void scroll_help(int lines);
    /// Листать открытый список — «Рекорды» или «Историю» — на rows.
    void scroll_list(int rows);
    /// Прокрутка по высоте курсора на полосе: верх — начало, низ — конец.
    void scroll_help_to(double y);
    /// Начать выбранный набор: он же — набор профиля.
    MeasureOptions start_selected();

    Profile& profile_;
    int profile_number_;
    bool tutorial_;
    int tutorial_step_ = 0;
    bool quit_asked_ = false;
    Panel panel_ = Panel::None;
    int selected_ = 0;
    int help_scroll_ = 0;
    int records_scroll_ = 0;
    int history_scroll_ = 0;
    bool dragging_help_ = false;  // ЛКМ нажата на полосе и ещё не отпущена
    ThemeEditor editor_;
    int dragging_channel_ = -1;  // ползунок цвета под зажатой ЛКМ; нет — −1
    Vec2 cursor_;  // курсор прошлого кадра — для колёсика
    Nanoseconds entered_at_ = 0;
    std::vector<MenuRequest> requests_;
};

}  // namespace aim::core
