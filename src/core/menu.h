#pragma once

// Главное меню без окна: закреплённые сценарии с прокруткой (D-65, D-109)
// — выбор щелчком, замер — щелчком по выбранной строке или плашке (D-70),
// «✎» у своего — редактор сценария: имя и все опции замера (конструктор,
// D-37), сохранить, новым или удалить; «★» и рекорд на плашке — страница
// сценария (D-90); «+ Из каталога» — предустановленные: закрепить или
// копию к себе (D-105, D-109); кнопки
// внизу и панели поверх меню, туториал первого
// запуска, переключатель эффектов — щелчок по пустому месту и строка
// настроек (D-47), редактор темы (D-51). Геометрия — core/layout.h.
//
// Файлы меню не трогает: что записать и что прочитать, программа берёт из
// take_requests.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "core/ai_panel.h"
#include "core/flow.h"
#include "core/hardware.h"
#include "core/layout.h"
#include "core/profile.h"
#include "core/scenario_replays.h"
#include "core/shoot.h"
#include "core/studio_screen.h"
#include "core/theme_editor.h"
#include "core/wizard.h"

namespace aim::core {

enum class Panel : std::uint8_t {
    None,
    Help,
    Settings,
    Scenario,  ///< страница сценария: рекорд, лучшие замеры, его замеры (D-90)
    Achievements,
    History,
    Profiles,
    Constructor,  ///< редактор сценария: имя и конструктор опций (D-37, D-65)
    ThemeEditor,  ///< редактор темы (D-51)
    Calibration,  ///< калибровка оборудования: ввод чисел и съёмка (D-89)
    Health,  ///< «Здоровье»: оценка, замер, серия, год рождения (D-88, D-96)
    HealthSurvey,  ///< опрос перед замером здоровья (D-96)
    Wizard,   ///< мастер упражнения — «Новый сценарий» (D-101)
    Catalog,  ///< предустановленные — «+ Из каталога» (D-105, D-109)
    Studio,   ///< «Конструктор» во всё окно (D-110, core/studio_screen.h)
};

// SaveProfile, ScenarioChanged и ScenarioDeleted — core/studio.h; SaveDock —
// core/studio_screen.h.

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
/// Следующий набор оборудования по кругу, затем «без поправки» (D-89):
/// наборы — у компьютера, их знает программа.
struct NextHardware {};
/// «Сохранить набор» в калибровке (D-89): новый набор — в наборы
/// компьютера, он и выбран; дату ставит программа.
struct SaveHardware {
    HardwareSet set;
};
/// «Экран съёмки» в калибровке (D-89, способ 2): программа открывает его в
/// Flow; по возврату — set_shots.
struct StartShoot {};
/// «Экран замера» второй мышью (D-89, способ 3): программа открывает его в
/// Flow; по возврату — set_sensor_result.
struct StartSensor {};
/// «Начать» замер здоровья (D-88, D-96): протокол и ответы опроса перед
/// ним (опрос выключен или пропущен — пусто); программа начинает его в Flow.
struct StartHealth {
    HealthProtocol protocol = HealthProtocol::Short;
    std::optional<HealthSurvey> survey;
};
/// Реплей лучшего замера набора параметров — «▶» на странице сценария или
/// щелчок по набору в «Истории» (D-39, D-90); есть ли он — знает программа.
struct PlayReplay {
    MeasureOptions options;
};
/// «▶» у замера when в списке страницы сценария id — его реплей из каталога
/// сценария (D-95).
struct PlayRunReplay {
    int scenario = 0;
    LocalTime when;
};
/// «☆/★» у замера when страницы сценария id — в избранные и обратно; keep —
/// «Хранить последних» сценария (D-87, D-95).
struct ToggleFavorite {
    int scenario = 0;
    LocalTime when;
    int keep = kDefaultReplayKeep;
};
/// «Хранить последних» сценария id сменилось на keep: лишние старые — вон.
struct KeepReplays {
    int scenario = 0;
    int keep = kDefaultReplayKeep;
};
/// «Экспорт» на странице своего сценария id (D-97, D-109): его файл — в
/// папку сохранений.
struct ExportScenario {
    int scenario = 0;
};
/// «Импорт» в настройках (D-97): системный диалог выбора файла сценария;
/// прочитанный — import_scenario.
struct ImportScenario {};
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
/// Нейросеть в редакторе (D-98): AiSend, AiCancel, AiCheck, AiSaveKey и
/// SaveAi — core/ai_panel.h.
using MenuRequest =
    std::variant<SaveProfile, SwitchProfile, ExportHistory, OpenDataFolder, ChooseDataFolder,
                 PlayReplay, PlayRunReplay, ToggleFavorite, KeepReplays, ScenarioChanged,
                 ScenarioDeleted, ExportScenario, ImportScenario, NextTheme, EditTheme, SaveTheme,
                 NextLanguage, Quit, NextHardware, SaveHardware, StartShoot, StartSensor,
                 StartHealth, AiSend, AiCancel, AiCheck, AiSaveKey, SaveAi, VideoPick, VideoProbe,
                 VideoThumb, FfmpegCheck, SaveDock>;

/// Вид редактора сценария (D-97, D-98, D-102): опции варианта, переход
/// этапа, нейросеть или «О сценарии».
enum class EditorView : std::uint8_t { Options, Transition, Ai, About };
inline constexpr int kEditorViews = 4;
static_assert(static_cast<int>(EditorView::About) == kAboutTab);
/// Поле вида «О сценарии», куда идёт набор (D-102); нет — имя сценария.
enum class AboutField : std::uint8_t { None, Description, Tags, Author };

/// Шагов туториала первого запуска.
inline constexpr int kTutorialSteps = 4;

class Menu final : public MenuInput {
public:
    /// profile — профиль игрока (настройки и эффекты меню меняются в нём);
    /// show_tutorial — туториал при запуске: профиль его ещё не видел.
    Menu(Profile& profile, int profile_number, bool show_tutorial);

    /// Меню показано в момент now: строки списка появляются заново.
    void enter(Nanoseconds now);
    /// Курсор над меню: строка списка под ним подсвечена, если панелей и
    /// туториала нет; выбирает её только щелчок (D-70).
    void hover(Vec2 cursor, Nanoseconds now);
    /// Ползунок справки и ползунок цвета в редакторе темы тянутся, пока
    /// зажата ЛКМ, нажатая на них; left_held — состояние ЛКМ в кадре.
    void drag(Vec2 cursor, bool left_held);

    std::optional<RunPlan> click(const ClickInput& click) override;
    void key(const KeyInput& key) override;
    void wheel(const WheelInput& wheel) override;
    void text(const TextInput& text) override;

    /// Сценарий из файла импорта (D-97) — свой в конец списка с новым
    /// номером, закреплён и выбран (D-109); список своих полон — false.
    bool import_scenario(Scenario scenario);

    /// Профиль сменился (программа открыла другой файл): номер и выбранный
    /// сценарий — его.
    void set_profile_number(int number);
    /// Где реплеи сценариев (D-95): у каких замеров страницы есть реплей.
    /// Нет — реплеев замеров на странице нет.
    void set_replay_shelf(const ReplayShelf* shelf) { shelf_ = shelf; }
    /// Сценарий последнего начатого замера (D-95): строка списка или
    /// плашка — выбранный; «Начать» в редакторе — редактируемый, если
    /// параметры равны его записанным; иначе — пусто, замер без сценария.
    [[nodiscard]] std::optional<int> run_scenario() const override { return run_scenario_; }
    /// «Конструктор» (D-110) — во всё окно.
    [[nodiscard]] bool full_window() const override { return panel_ == Panel::Studio; }
    /// Окно программы сейчас — поле в логических пикселях (D-52):
    /// «Конструктору».
    void set_field(Field field) { studio_.set_field(field); }
    /// «Конструктор»: вкладки, окна, правка (core/studio_screen.h).
    [[nodiscard]] StudioScreen& studio() { return studio_; }
    [[nodiscard]] const StudioScreen& studio() const { return studio_; }
    /// Страница сценария (D-95): «Избранные» вместо «Все» и её замеры —
    /// индексы profile.runs, свежие первыми.
    [[nodiscard]] bool page_favorites() const { return page_favorites_; }
    [[nodiscard]] std::vector<std::size_t> page_runs() const;
    /// Реплеи сценария страницы; нет каталога или полки — пусто.
    [[nodiscard]] ScenarioReplays page_replays() const;
    /// Редактор темы — на месте настроек (ответ на EditTheme): правится
    /// theme с основой base, запишется темой name; new_file — файла ещё нет.
    void open_theme_editor(const Theme& theme, std::string base, std::string name, bool new_file);
    [[nodiscard]] const ThemeEditor& theme_editor() const { return editor_; }
    /// Тема из SaveTheme записана: редактор — к настройкам. Не записана —
    /// редактор открыт с правками.
    void theme_saved();

    // ---- «Здоровье» (D-88, D-96) ----

    /// Открыть «Здоровье» — и после замера здоровья: оценка его сессии.
    void open_health();
    /// Сегодня — для недели оценки; ключ оборудования сейчас — подсказать
    /// новую серию (программа даёт, пока «Здоровье» открыто).
    void set_today(const LocalTime& today) { today_ = today; }
    [[nodiscard]] const LocalTime& today() const { return today_; }
    void set_health_key(std::string key) { health_key_ = std::move(key); }
    /// Протокол вкладки — оценки и замера.
    [[nodiscard]] HealthProtocol health_protocol() const {
        return health_long_ ? HealthProtocol::Long : HealthProtocol::Short;
    }
    /// Сессии серии игрока и протокола вкладки и их оценка: считается заново,
    /// когда сменились вкладка, серия, число сессий или день.
    [[nodiscard]] const std::vector<HealthSession>& health_sessions() const;
    [[nodiscard]] const HealthReport& health_report() const;
    /// Ключ оборудования сейчас — не тот, что у последней сессии серии.
    [[nodiscard]] bool health_key_changed() const;
    /// Опрос перед замером: ответы до «Начать».
    [[nodiscard]] const HealthSurvey& survey() const { return survey_; }
    /// Плашка «Начать новую серию?»: Enter — новая, Esc — прежняя.
    [[nodiscard]] bool series_asked() const { return series_asked_; }

    /// Выбранная строка списка: закреплённый profile.pinned или, равная их
    /// числу, — «Новый сценарий». «+ Из каталога» не выбирается — щелчок
    /// открывает каталог (D-105).
    [[nodiscard]] int selected() const;
    /// Закреплённых — строк сценариев в списке (D-109); сценарий строки
    /// index — нет такого — nullptr.
    [[nodiscard]] int pins() const { return static_cast<int>(profile_.pinned.size()); }
    [[nodiscard]] const Scenario* row_scenario(int index) const;
    /// Сценарий под курсором (или «Новый сценарий»); нет — пусто.
    [[nodiscard]] std::optional<int> hovered() const { return hovered_; }
    /// Опции выбранной строки: сценария или нового — по умолчанию.
    [[nodiscard]] MeasureOptions selected_options() const;
    /// Первая видимая строка списка (D-65).
    [[nodiscard]] int list_scroll() const { return list_scroll_; }
    /// Фильтр списка (D-102), который действует (live_filter), и строки
    /// списка по порядку: подходящие закреплённые, «Новый сценарий» (номер,
    /// равный их числу) и последней — «+ Из каталога» (на 1 больше, D-105).
    [[nodiscard]] ListFilter list_filter() const;
    [[nodiscard]] std::vector<int> list_items() const;
    /// Редактор сценария: какой свой правится — его номер (Scenario::id);
    /// новый — пусто. Сам сценарий — edited (нет — nullptr).
    [[nodiscard]] std::optional<int> editing() const { return editing_; }
    [[nodiscard]] const Scenario* edited() const;
    /// Опции и имя в редакторе — до записи: опции — правимого варианта
    /// этапа (D-97).
    [[nodiscard]] const MeasureOptions& draft() const { return draft_; }
    /// Этапы редактора с правками правимого варианта.
    [[nodiscard]] std::vector<Stage> draft_stages() const;
    /// Редактор этапов (D-97): этапы как есть (правимый вариант — в
    /// draft()), правимый этап и вариант (с 0), вид — «Переход» (условие,
    /// попытки, сдвиг, удаление) или «Опции» варианта.
    [[nodiscard]] const std::vector<Stage>& editor_stages() const { return draft_stages_; }
    [[nodiscard]] int draft_stage() const { return draft_stage_; }
    [[nodiscard]] int draft_variant() const { return draft_variant_; }
    [[nodiscard]] EditorView editor_view() const { return editor_view_; }
    [[nodiscard]] bool editor_transition() const { return editor_view_ == EditorView::Transition; }
    /// Нейросеть редактора (D-98): программа даёт ей настройки, ключ и итог
    /// разговора.
    [[nodiscard]] AiPanel& ai() { return ai_; }
    [[nodiscard]] const AiPanel& ai() const { return ai_; }
    /// Сценарий редактора — имя и этапы с правками.
    [[nodiscard]] ScenarioDraft editor_draft() const;
    [[nodiscard]] const std::string& draft_name() const { return name_; }
    /// «О сценарии» (D-102): описание, сложность и автор редактора, метки —
    /// как набраны, поле набора; версия, которую даст «Сохранить».
    [[nodiscard]] const ScenarioAbout& draft_about() const { return draft_about_; }
    [[nodiscard]] const std::string& tags_input() const { return tags_input_; }
    [[nodiscard]] AboutField about_field() const { return about_field_; }
    [[nodiscard]] int draft_version() const;
    /// Заготовки редактора (D-92): список открыт; отмеченные — по порядку
    /// отметки, опции редактора — их сумма (preset_sum).
    [[nodiscard]] bool presets_open() const { return presets_open_; }
    [[nodiscard]] const std::vector<int>& preset_marks() const { return preset_marks_; }
    /// Записать можно: имя не пустое, «новым» — и место в списке есть.
    [[nodiscard]] bool can_save(bool as_new) const;
    /// Мастер упражнения (D-101): шаг, ответы, этап; «Начать» — есть место
    /// в списке.
    [[nodiscard]] const Wizard& wizard() const { return wizard_; }
    [[nodiscard]] bool wizard_can_start() const {
        return static_cast<int>(profile_.scenarios.size()) < kMaxScenarios;
    }
    /// Каталог (D-105, D-109): записи — предустановленные (core/catalog.h);
    /// выбранная запись, фильтр, который действует, и записи по фильтру;
    /// первая видимая строка. Выбранная закреплена — «Открепить», иначе
    /// «Закрепить»; «Копировать к себе» — место среди своих есть.
    [[nodiscard]] const std::vector<Scenario>& catalog() const { return catalog_; }
    [[nodiscard]] int catalog_entry() const { return catalog_entry_; }
    [[nodiscard]] ListFilter catalog_filter() const;
    [[nodiscard]] std::vector<int> catalog_items() const;
    [[nodiscard]] int catalog_scroll() const { return catalog_scroll_; }
    [[nodiscard]] bool catalog_pinned() const;
    [[nodiscard]] bool catalog_has_room() const { return wizard_can_start(); }
    /// Плашка «Удалить сценарий?» (D-65): Enter — удалить, Esc или щелчок —
    /// оставить.
    [[nodiscard]] bool delete_asked() const { return delete_asked_; }
    /// Калибровка (D-89): набор до записи — имя как набрано и поправки;
    /// способ — вкладка (ввод чисел или съёмка).
    [[nodiscard]] const HardwareSet& calibration() const { return calibration_; }
    /// Съёмка (D-89, способ 2): что видела программа у вспышек экрана съёмки
    /// и кадров на видео у каждой (0 — не введено); поправка по ним.
    void set_shots(std::vector<std::optional<double>> visible);
    [[nodiscard]] const std::vector<std::optional<double>>& shot_visible() const {
        return shot_visible_;
    }
    [[nodiscard]] const std::vector<int>& shot_frames() const { return shot_frames_; }
    [[nodiscard]] std::optional<double> shot_correction() const;
    /// Вторая мышь (D-89, способ 3): замер возможен — у программы свой поток
    /// сырого ввода (Windows, D-24); его знает программа.
    void set_sensor_available(bool available) { sensor_available_ = available; }
    [[nodiscard]] bool sensor_available() const { return sensor_available_; }
    /// Итог замера второй мышью: поправка монитора (нет — пусто), замечено
    /// смен из скольких; замера не было — смен 0.
    void set_sensor_result(std::optional<double> correction, int seen, int flips);
    [[nodiscard]] std::optional<double> sensor_correction() const { return sensor_correction_; }
    [[nodiscard]] int sensor_seen() const { return sensor_seen_; }
    [[nodiscard]] int sensor_flips() const { return sensor_flips_; }
    /// Записать набор можно: имя не пустое; у съёмки и второй мыши — и
    /// поправка есть.
    [[nodiscard]] bool can_save_hardware() const;
    /// Меню ждёт набора текста — открыт редактор сценария, калибровка или
    /// окно «Код» с фокусом: программа включает ввод текста системы.
    [[nodiscard]] bool wants_text() const;
    /// Вид нейросети на виду: в редакторе или окном «Нейросеть»
    /// «Конструктора» — программа даёт ей ключ и расход.
    [[nodiscard]] bool ai_shown() const;
    /// Фокус — на окне «Код» «Конструктора» (D-111): Ctrl+V — командой
    /// окна, а не текстом.
    [[nodiscard]] bool code_focused() const {
        return panel_ == Panel::Studio && !tutorial_ && studio_.wants_text();
    }
    [[nodiscard]] Panel panel() const { return panel_; }
    [[nodiscard]] bool tutorial_shown() const { return tutorial_; }
    /// Плашка «Выйти из программы?» (D-62): Esc в меню без панелей и
    /// туториала; Enter — выход, Esc или щелчок — обратно в меню.
    [[nodiscard]] bool quit_asked() const { return quit_asked_; }
    [[nodiscard]] int tutorial_step() const { return tutorial_step_; }
    /// Справка: первая видимая строка (0…kHelpMaxScroll).
    [[nodiscard]] int help_scroll() const { return help_scroll_; }
    /// Страница сценария (D-90): какой сценарий — его номер (Scenario::id,
    /// свой или предустановленный); первый видимый его замер, свежие сверху.
    [[nodiscard]] int page_scenario() const { return page_; }
    /// Набор параметров, чью статистику показывает страница: у составного
    /// сценария — по «◀»/«▶» (scenario_sets, D-97), у простого — его набор.
    [[nodiscard]] MeasureOptions page_options() const;
    /// Номер набора страницы среди наборов сценария (с 0).
    [[nodiscard]] int page_set() const { return page_set_; }
    [[nodiscard]] int page_scroll() const { return page_scroll_; }
    /// «История»: вкладка «Все наборы» (D-90) — наборы параметров с рекордом
    /// и средним вместо замеров.
    [[nodiscard]] bool history_sets() const { return history_sets_; }
    /// «История»: первый видимый замер или набор, свежие сверху; листаются,
    /// как справка.
    [[nodiscard]] int history_scroll() const { return history_scroll_; }
    [[nodiscard]] int profile_number() const { return profile_number_; }
    [[nodiscard]] Nanoseconds entered_at() const { return entered_at_; }

    std::vector<MenuRequest> take_requests();

private:
    [[nodiscard]] Nanoseconds since_entered(Nanoseconds t) const;
    void close_tutorial();
    void click_settings(Vec2 p);
    void click_calibration(Vec2 p);
    void key_calibration(Key key);
    void save_hardware();
    void click_help(Vec2 p);
    void click_history(Vec2 p);
    void click_page(Vec2 p);
    /// Страница сценария строки index (D-90): он же выбран.
    void open_page(int index);
    void click_health(Vec2 p);
    void click_survey(Vec2 p);
    /// Начать замер здоровья протокола вкладки с ответами survey.
    void start_health(std::optional<HealthSurvey> survey);
    /// Сессии и оценка — заново, если сменилось, от чего они.
    void refresh_health() const;
    void click_theme_editor(Vec2 p);
    /// Канал channel цвета — по месту x на его ползунке.
    void set_channel_at(int channel, double x);
    /// Колёсико в редакторе темы: над списком — листать, над ползунком —
    /// канал на notches.
    void wheel_theme_editor(int notches);
    void key_theme_editor(Key key);
    /// Щелчок в редакторе сценария; «Начать» — этапы редактора.
    std::optional<RunPlan> click_constructor(Vec2 p);
    void key_editor(Key key);
    /// Редактор своего сценария id; новый — пусто, опции по умолчанию.
    void open_editor(std::optional<int> id);
    /// Записать редактор в его сценарий или новым в конец своих —
    /// закреплённым (D-109). Номер записанного; не записан — 0.
    int save_draft(bool as_new);
    /// Кнопка «Конструктор» в редакторе (D-110): записать, как
    /// «Сохранить», и открыть сценарий вкладкой «Конструктора».
    void editor_to_studio();
    /// Щелчок и клавиша в «Конструкторе»; «Начать» — этапы его вкладки.
    std::optional<RunPlan> click_studio(const ClickInput& click);
    /// «Конструктор» закрыт — к меню; сценарий вкладки выбран.
    void close_studio();
    /// Сценарий мастера, открытого из «Конструктора», — новым своим во
    /// вкладке (D-110), и снова «Конструктор». Список полон — пусто.
    std::optional<int> wizard_into_studio();
    /// Мастер из «Конструктора» закрыт без сценария — снова «Конструктор».
    void wizard_back_to_studio();
    /// Окно «Нейросеть» «Конструктора» (D-98, D-110): сценарий вкладки —
    /// черновиком для модели и обратно; другая вкладка — разговор заново.
    [[nodiscard]] ScenarioDraft studio_draft() const;
    void apply_studio_draft(const ScenarioDraft& d);
    void sync_ai_tab();
    /// Отметка заготовки i в списке (D-92): снять или поставить, если
    /// подходит; опции — сумма отмеченных.
    void toggle_preset(int i);
    /// Мастер с первого шага — на «Новом сценарии» (D-101).
    void open_wizard();
    /// Щелчок в мастере: ответ, вкладка шага, строка, кнопки; «Начать» —
    /// сценарий мастера в список и его замер.
    std::optional<RunPlan> click_wizard(Vec2 p);
    void key_wizard(Key key);
    /// Сценарий мастера — в редактор как новый, до записи.
    void wizard_to_editor();
    /// Каталог (D-105) поверх меню; закрыт — к back (меню или настройки).
    /// Выбрана первая незакреплённая запись.
    void open_catalog(Panel back);
    void close_catalog() { panel_ = catalog_back_; }
    void click_catalog(Vec2 p);
    void key_catalog(Key key);
    /// Выбрать запись i каталога: строка — на виду.
    void select_entry(int i);
    void scroll_catalog(int rows);
    /// «Закрепить» выбранную запись — в конец закреплённых, она и выбрана
    /// в меню; закреплена — «Открепить» (D-109).
    void pin_entry();
    /// «Копировать к себе»: копия выбранной — свой сценарий, закреплён и
    /// выбран (D-109).
    void copy_entry();
    /// Удалить сценарий редактора (Enter на плашке).
    void delete_edited();
    /// Редактор этапов (D-97): правимый вариант — в этапы и обратно; выбрать,
    /// добавить этап или вариант; щелчок в виде «Переход».
    void commit_draft();
    void load_draft();
    void select_stage(int index);
    void select_variant(int index);
    void add_stage();
    void add_variant();
    void click_transition(Vec2 p);
    /// Щелчок по виду «О сценарии»: мимо его строк — false.
    bool click_about(Vec2 p);
    /// Вид редактора view: набор — в его поле (нейросеть, «О сценарии»)
    /// или в имя.
    void show_view(EditorView view);
    /// Изменённые описание, метки и автор — в границах (D-102).
    [[nodiscard]] ScenarioAbout edited_about() const;
    /// Сценарий редактора — из d (нейросеть: «Применить», «Вернуть прежний»).
    void set_editor_draft(const ScenarioDraft& d);
    /// Щелчок по списку сценариев; щелчок мимо — пусто.
    std::optional<std::optional<RunPlan>> click_list(const ClickInput& click);
    /// Листать список меню на rows; строка index — на виду.
    void scroll_menu(int rows);
    void show_row(int index);
    /// Выбрать строку index; сценарий — и в профиль.
    void select(int index);
    /// Выбрать закреплённый id, его строка — на виду.
    void select_pinned(int id);
    [[nodiscard]] int list_rows() const;
    void scroll_help(int lines);
    /// Листать открытый список — страницу сценария или «Историю» — на rows.
    void scroll_list(int rows);
    /// Строк открытого списка на экран: страница — kPageRows, «История» —
    /// kHistoryRows.
    [[nodiscard]] int list_page() const;
    /// Прокрутка по высоте курсора на полосе: верх — начало, низ — конец.
    void scroll_help_to(double y);
    /// Начать выбранный сценарий: он же — сценарий профиля; «Новый
    /// сценарий» — редактор.
    std::optional<RunPlan> start_selected();

    Profile& profile_;
    int profile_number_;
    bool tutorial_;
    int tutorial_step_ = 0;
    bool quit_asked_ = false;
    Panel panel_ = Panel::None;
    int selected_ = 0;
    std::optional<int> hovered_;
    int list_scroll_ = 0;
    ListFilter filter_;  // фильтр списка (D-102): до выхода или смены профиля
    std::optional<int> editing_;  // номер правимого своего сценария
    std::vector<Stage> draft_stages_{Stage{}};  // этапы редактора (D-97)
    int draft_stage_ = 0;                       // правимый этап
    int draft_variant_ = 0;                     // и его вариант
    MeasureOptions draft_;                      // опции правимого варианта
    EditorView editor_view_ = EditorView::Options;  // опции, переход, нейросеть, о сценарии
    ScenarioAbout draft_about_;                  // о сценарии (D-102): правки
    std::string tags_input_;                     // метки — как набраны
    AboutField about_field_ = AboutField::None;  // поле набора; нет — имя
    AiPanel ai_;
    Wizard wizard_;               // мастер упражнения (D-101)
    bool wizard_studio_ = false;  // мастер открыт из «Конструктора» (D-110)
    int ai_tab_ = 0;  // сценарий вкладки, о котором разговор нейросети
    // Каталог (D-105): записи, выбранная, первая видимая, фильтр, куда
    // вернуться.
    std::vector<Scenario> catalog_;
    int catalog_entry_ = 0;
    int catalog_scroll_ = 0;
    ListFilter catalog_filter_;
    Panel catalog_back_ = Panel::None;
    std::string name_;
    const ReplayShelf* shelf_ = nullptr;  // реплеи сценариев (D-95)
    std::optional<int> run_scenario_;     // сценарий начатого замера
    bool page_favorites_ = false;         // страница: «Избранные»
    bool presets_open_ = false;  // заготовки редактора (D-92): список открыт
    std::vector<int> preset_marks_;  // и отмеченные по порядку отметки
    HardwareSet calibration_;        // калибровка: набор до записи (D-89)
    std::vector<std::optional<double>> shot_visible_;  // съёмка: видимое у вспышек
    std::vector<int> shot_frames_;                     // и кадров на видео
    bool sensor_available_ = false;  // вторая мышь: есть свой поток сырого ввода
    std::optional<double> sensor_correction_;  // её итог: поправка монитора,
    int sensor_seen_ = 0;                      // замечено смен
    int sensor_flips_ = 0;                     // из скольких
    bool delete_asked_ = false;
    // «Здоровье» (D-88, D-96): вкладка 10 мин, опрос, плашка новой серии,
    // сегодня, ключ оборудования и кэш оценки.
    bool health_long_ = false;
    HealthSurvey survey_;
    bool series_asked_ = false;
    LocalTime today_;
    std::string health_key_;
    struct HealthCache {
        HealthProtocol protocol = HealthProtocol::Short;
        int series = 0;
        std::size_t count = 0;
        int day = 0;
        LocalTime last;  // последняя сессия профиля
        std::vector<HealthSession> sessions;
        HealthReport report;
    };
    mutable HealthCache health_cache_;
    mutable bool health_cached_ = false;
    int help_scroll_ = 0;
    int page_ = 0;  // страница сценария: его номер (D-90)
    int page_scroll_ = 0;
    int page_set_ = 0;  // набор страницы среди наборов сценария (D-97)
    bool history_sets_ = false;  // «История»: вкладка «Все наборы»
    int history_scroll_ = 0;
    bool dragging_help_ = false;  // ЛКМ нажата на полосе и ещё не отпущена
    ThemeEditor editor_;
    int dragging_channel_ = -1;  // ползунок цвета под зажатой ЛКМ; нет — −1
    Vec2 cursor_;  // курсор прошлого кадра — для колёсика
    Nanoseconds entered_at_ = 0;
    StudioScreen studio_;  // «Конструктор» (D-110)
    std::vector<MenuRequest> requests_;
};

}  // namespace aim::core
