#pragma once

// Геометрия меню и панелей в логических 800×600 — одна на отрисовку и
// попадания (AUD-24).

#include <array>

#include "core/screen.h"
#include "core/target.h"
#include "core/time.h"

namespace aim::core {

/// Прямоугольник окна [x1, x2] × [y1, y2] — границы входят, как у проверок
/// попадания образца.
struct Rect {
    int x1 = 0;
    int y1 = 0;
    int x2 = 0;
    int y2 = 0;

    [[nodiscard]] bool contains(Vec2 p) const {
        return p.x >= static_cast<double>(x1) && p.x <= static_cast<double>(x2) &&
               p.y >= static_cast<double>(y1) && p.y <= static_cast<double>(y2);
    }

    friend bool operator==(const Rect&, const Rect&) = default;
};

inline constexpr int kW = kWindowWidth;
inline constexpr int kH = kWindowHeight;

// ---- Меню ----
inline constexpr Rect kPlate{50, 40, 50 + 330, 40 + 240};  ///< плашка-превью сценария
// Список сценариев (D-65): kMenuRows строк сразу — сценарии и последней
// «Новый сценарий»; длиннее — листается. Двенадцать строк по 17 px под
// фильтром (D-102) — все встроенные с «Перебежкой» (D-66) и «Новый
// сценарий» над описанием.
inline constexpr int kButtonsX = 420;
inline constexpr int kButtonsY = 23;
inline constexpr int kButtonW = 330;
inline constexpr int kButtonH = 17;
inline constexpr int kButtonGap = 2;
/// Фильтр списка (D-102) — над строками: щелчок — следующий по кругу.
inline constexpr Rect kMenuFilter{kButtonsX, 4, kButtonsX + kButtonW, kButtonsY - 3};
inline constexpr int kMenuRows = 12;
inline constexpr Rect kDescription{420, 252, 420 + 330, 252 + 90};  ///< график — ниже
// Список — над описанием.
static_assert(kButtonsY + kMenuRows * (kButtonH + kButtonGap) - kButtonGap <= kDescription.y1);

/// Видимая строка i списка (0…kMenuRows − 1) через since_enter после входа
/// в меню: появляется каскадом — через i·80 мс, за 400 мс, снизу на 20 px.
Rect menu_row(int i, Nanoseconds since_enter);
/// Доля появления строки i, 0…1.
double menu_row_entry(int i, Nanoseconds since_enter);
/// Значок «✎» у правого края строки i: щелчок — редактор сценария (D-65).
Rect menu_row_edit(int i, Nanoseconds since_enter);
/// Значок «★» левее «✎»: щелчок — страница сценария (D-90).
Rect menu_row_page(int i, Nanoseconds since_enter);
/// Рекорд выбранного сценария на плашке-превью: щелчок — его страница
/// (D-90); мимо него плашка — замер.
Rect plate_record();
/// Полоса прокрутки списка — справа от строк.
Rect menu_track();

/// Кнопки внизу меню: Справка, Настройки, Награды, История, Профиль;
/// рекорды — на странице сценария (D-90).
enum class MiniButton : unsigned char { Help, Settings, Achievements, History, Profile, Health };
inline constexpr std::array<MiniButton, 6> kMiniButtons{
    MiniButton::Help,    MiniButton::Settings, MiniButton::Achievements,
    MiniButton::History, MiniButton::Profile,  MiniButton::Health};
Rect mini_button(MiniButton b);

// ---- Итог замера (D-46) ----
/// Кнопки итога: «Дальше» у этапа составного сценария (D-97), «Ещё раз»,
/// «В меню» и «Реплей» у нового рекорда набора.
enum class ResultButton : unsigned char { Next, Again, Menu, Replay };
/// Столбцы итога: параметры замера слева, меры справа.
inline constexpr int kResultParamsX1 = 40;
inline constexpr int kResultParamsX2 = 380;
inline constexpr int kResultMeasuresX1 = 420;
inline constexpr int kResultMeasuresX2 = 760;
inline constexpr int kResultButtonW = 106;
/// Четыре кнопки (этап сценария с реплеем, D-97) — уже: в столбце мер.
inline constexpr int kResultButtonNarrowW = 76;
inline constexpr int kResultButtonH = 32;
inline constexpr int kResultButtonGap = 10;
inline constexpr int kResultButtonsY = 516;
/// Кнопки — по центру столбца мер, четыре — уже; with_replay — есть ли
/// «Реплей», with_next — «Дальше» (без неё её места нет: пусто).
Rect result_button(ResultButton b, bool with_replay, bool with_next = false);
/// Щелчок, начатый в замере, кнопки итога не нажимает (AUD-02): они
/// срабатывают через это время после появления итога.
inline constexpr Nanoseconds kResultButtonsDelay = ms(500);

// ---- Настройки ----
inline constexpr int kSettingsW = 480;
inline constexpr int kSettingsH = 550;
inline constexpr int kSettingsRowH = 30;
inline constexpr int kSettingsButton = 28;
// Ряды настроек по порядку.
inline constexpr int kSettingsAverageRow = 0;  ///< среднее за N, «−»/«+» (D-38)
inline constexpr int kSettingsSensitivityRow = 1;  ///< чувствительность 3D, «−»/«+» (D-58)
inline constexpr int kSettingsSoundRow = 2;
inline constexpr int kSettingsThemeRow = 3;
inline constexpr int kSettingsFontRow = 4;         ///< шрифт (D-43)
inline constexpr int kSettingsLanguageRow = 5;     ///< язык интерфейса (D-54)
inline constexpr int kSettingsMenuEffectsRow = 6;  ///< эффекты меню (D-47)
inline constexpr int kSettingsTexturesRow = 7;  ///< узоры 3D-сцен по кругу (D-104)
inline constexpr int kSettingsHudRow = 8;       ///< интерфейс замера (D-45)
inline constexpr int kSettingsReplaysRow = 9;   ///< запись реплеев (D-45)
inline constexpr int kSettingsOpenFolderRow = 10;  ///< открыть папку сохранений (D-33)
inline constexpr int kSettingsChooseFolderRow = 11;  ///< выбрать её (D-33)
inline constexpr int kSettingsBuiltinsRow = 12;  ///< «Вернуть встроенные» сценарии (D-65)
inline constexpr int kSettingsHardwareRow = 13;  ///< набор оборудования и калибровка (D-89)
inline constexpr int kSettingsResetRow = 14;
Rect settings_panel();
int settings_row_y(int row);
Rect settings_minus(int row);
Rect settings_plus(int row);
/// Строка-кнопка во всю ширину панели.
Rect settings_toggle(int row);
Rect settings_reset();
/// Строка «Тема»: слева — следующая тема по кругу, справа — «Изменить»
/// (редактор темы, D-51).
Rect settings_theme_cycle();
Rect settings_theme_edit();
/// Строка «Оборудование» (D-89): слева — следующий набор по кругу, справа —
/// «Калибровка» (мастер калибровки).
Rect settings_hardware_cycle();
Rect settings_hardware_calibrate();
/// Строка сценариев: слева — «Вернуть встроенные» (D-65), справа —
/// «Импорт» сценария из файла (D-97).
Rect settings_builtins();
Rect settings_import();

// ---- Калибровка (D-89): ввод чисел, съёмка телефоном, вторая мышь ----
inline constexpr int kCalibrationW = 680;
inline constexpr int kCalibrationH = 560;
/// Вкладка способа i (0 — ввод чисел, 1 — съёмка, 2 — вторая мышь) под
/// заголовком.
Rect calibration_tab(int i);
inline constexpr int kCalibrationTabs = 3;
/// Поправки по порядку: монитор, мышь.
inline constexpr int kCalibrationMonitor = 0;
inline constexpr int kCalibrationMouse = 1;
Rect calibration_panel();
/// Поле имени набора.
Rect calibration_name();
/// Строка поправки i: подпись и «−»/«+»; подсказка — под ней
/// (calibration_hint_y).
Rect calibration_row(int i);
Rect calibration_minus(int i);
Rect calibration_plus(int i);
/// Верх первой строки подсказки к поправке i.
int calibration_hint_y(int i);
/// Строк подсказки у поправки и их шаг.
inline constexpr int kCalibrationHintLines = 5;
inline constexpr int kCalibrationHintH = 19;
enum class CalibrationButton : unsigned char { Save, Cancel };
Rect calibration_button(CalibrationButton b);
/// Съёмка: строк инструкции и её верх; «Экран съёмки»; строка вспышки i
/// (два столбца по пять) и её «−»/«+»; строка итога.
inline constexpr int kShootHintLines = 6;
int shoot_hint_y();
Rect calibration_shoot_button();
Rect calibration_shot(int i);
Rect calibration_shot_minus(int i);
Rect calibration_shot_plus(int i);
int calibration_result_y();
/// Вторая мышь: инструкция — как у съёмки (shoot_hint_y), «Экран замера» —
/// на месте «Экрана съёмки»; строка итога; поправка мыши из обзоров —
/// строка с «−»/«+» и подсказка под ней.
inline constexpr int kSensorHintLines = 6;
inline constexpr int kSensorMouseHintLines = 2;
int sensor_result_y();
Rect sensor_mouse_row();
Rect sensor_mouse_minus();
Rect sensor_mouse_plus();

// ---- Справка ----
inline constexpr int kHelpW = 620;
inline constexpr int kHelpH = 400;
inline constexpr int kHelpTop = 56;  ///< от верха панели до первой строки
inline constexpr int kHelpLineH = 22;  ///< строка справки
Rect help_panel();
/// Полоса прокрутки справки: щелчок по ней — прокрутка к месту.
Rect help_track();

// ---- Редактор сценария (D-65): имя и конструктор опций (D-37) ----
inline constexpr int kConstructorW = 680;
inline constexpr int kConstructorH = 592;  ///< с вкладками этапов (D-97) — почти во всё окно
inline constexpr int kConstructorRowH = 30;  ///< шаг строк опций
Rect constructor_panel();
/// Поле имени сценария вверху панели; справа от него — вкладка «О
/// сценарии».
Rect editor_name();
/// Строка «Заготовки: …» под именем (D-92): щелчок открывает список.
Rect constructor_presets();
/// Этапы (D-97): справа от заготовок — вид «Опции» (0), «Переход» (1) или
/// «Нейросеть» (2, D-98); «О сценарии» (3, D-102) — справа от имени;
/// строкой ниже — вкладки этапов 0…kMaxStages и вариантов
/// 0…kMaxVariants: вкладка с номером, равным их числу, — «+».
inline constexpr int kAboutTab = 3;
Rect editor_view_tab(int tab);
Rect editor_stage_tab(int i);
Rect editor_variant_tab(int i);
/// Подписи «Этап:» и «Вариант:» — левее вкладок.
Rect editor_stage_label();
Rect editor_variant_label();
/// Открытый список заготовок — поверх строк опций; в нём заготовка i —
/// встроенный сценарий i с отметкой.
Rect constructor_presets_list();
Rect constructor_preset_item(int i);
/// Строка r на экране — r-я из shown_rows: щелчок переключает.
Rect constructor_row(int row);
Rect constructor_minus(int row);
Rect constructor_plus(int row);
/// Кнопки внизу редактора: «Начать» — замер с опциями редактора без
/// записи, «Сохранить» — в тот же сценарий (новый — в конец списка),
/// «Сохранить новым», «Удалить» — после плашки.
enum class EditorButton : unsigned char { Start, Save, SaveNew, Delete };
Rect editor_button(EditorButton b);
/// «Конструктор» (D-110) — между именем и вкладкой «О сценарии»: записать
/// и открыть сценарий вкладкой «Конструктора».
Rect editor_studio();

// ---- «О сценарии» в редакторе (D-102): на месте строк опций ----
/// Описание — поле в четыре строки опций; ниже — сложность (щелчок —
/// следующая), поля меток и автора, строка версии.
enum class AboutRow : unsigned char { Description, Difficulty, Tags, Author, Version };
inline constexpr int kAboutRows = 5;
Rect about_row(AboutRow row);

// ---- Мастер упражнения (D-101): на месте редактора ----
/// Вкладки шагов вверху: щелчок — к шагу.
Rect wizard_step_tab(int step);
/// Вопрос шага — слева под вкладками.
Rect wizard_question();
/// Ответ i (0…kMaxWizardAnswers − 1) — плитки в два столбца под вопросом.
Rect wizard_answer(int i);
/// Пояснение выбранного ответа — под плитками answers ответов.
Rect wizard_hint(int answers);
/// Живой предпросмотр справа — 4:3, как поле по умолчанию; подпись под
/// ним.
Rect wizard_preview();
Rect wizard_caption();
/// Строка r шага во всю ширину: подпись, «−»/«+» или значение справа.
inline constexpr int kWizardRows = 5;
Rect wizard_row(int r);
Rect wizard_minus(int r);
Rect wizard_plus(int r);
/// Кнопки внизу: «Назад» (на первом шаге — «Пустой редактор»), «В
/// редактор», «Дальше» (на последнем — «Начать»).
enum class WizardButton : unsigned char { Back, Editor, Next };
Rect wizard_button(WizardButton b);

// ---- Каталог встроенных упражнений (D-105): на месте редактора ----
/// Фильтр над списком — как у меню: щелчок — следующий по кругу.
Rect catalog_filter_box();
/// Видимая строка r списка (0…kCatalogRows − 1); справа — полоса
/// прокрутки.
inline constexpr int kCatalogRows = 14;
Rect catalog_row(int r);
Rect catalog_track();
/// Справа — живой предпросмотр первого этапа (4:3, как у мастера), под
/// ним — имя, сложность и метки, описание и этапы словами.
Rect catalog_preview();
Rect catalog_info();
/// Кнопки внизу: «Добавить» (уже есть — «В списке»), «Добавить копию»,
/// «Закрыть».
enum class CatalogButton : unsigned char { Add, AddCopy, Close };
Rect catalog_button(CatalogButton b);

// ---- Нейросеть в редакторе сценария (D-98): на месте строк опций ----
/// Вид запроса: поле запроса, «Отправить» (или «Прервать»), переход к
/// настройкам нейросети и обратно — справа; ответ модели и план — ниже;
/// «Применить», «Отбросить» и «Вернуть прежний» — внизу.
/// Место вида «Нейросеть» (D-98): в редакторе — от первой строки опций до
/// кнопок внизу; окну «Нейросеть» «Конструктора» — его место (D-110). Всё
/// ниже — в этом месте: сверху — от его верха, «Применить» и соседи — у
/// низа; не меньше kAiMinW × kAiMinH.
Rect ai_area();
inline constexpr int kAiMinW = 600;
inline constexpr int kAiMinH = 330;
Rect ai_request_box(const Rect& area = ai_area());
Rect ai_send(const Rect& area = ai_area());
Rect ai_settings_open(const Rect& area = ai_area());
/// «К запросу» в виде настроек — внизу справа, не на рядах настроек.
Rect ai_settings_close(const Rect& area = ai_area());
Rect ai_reply_area(const Rect& area = ai_area());
inline constexpr int kAiLineH = 20;  ///< строка ответа и поля запроса
Rect ai_apply(const Rect& area = ai_area());
Rect ai_discard(const Rect& area = ai_area());
Rect ai_revert(const Rect& area = ai_area());
/// Вид настроек: ряды по порядку; у ключа справа — «Удалить», у предела —
/// «−»/«+», у проверки — кнопка слева и итог правее; у пути к ffmpeg
/// (D-99) — «Проверить» справа, итог — рядом ниже.
enum class AiSettingRow : unsigned char {
    Provider,
    Model,
    Url,
    Key,
    Store,
    Limit,
    Usage,
    Check,
    Ffmpeg,
    FfmpegState
};
inline constexpr int kAiSettingRows = 10;
Rect ai_setting_row(AiSettingRow row, const Rect& area = ai_area());
Rect ai_key_clear(const Rect& area = ai_area());
Rect ai_limit_minus(const Rect& area = ai_area());
Rect ai_limit_plus(const Rect& area = ai_area());
Rect ai_check(const Rect& area = ai_area());
Rect ai_ffmpeg_check(const Rect& area = ai_area());

// ---- «По видео…» (D-99): запись игры к запросу нейросети ----
/// Кнопка вида записи — в ряду «Отправить», справа от неё.
Rect ai_video_open(const Rect& area = ai_area());
/// Вид записи: файл и «Выбрать…»; кадр шкалы слева, справа — начало и
/// длина отрезка с «−»/«+», число кадров, игра; шкала записи во всю ширину;
/// состояние и что уходит поставщику. «Приложить», «Убрать» и «К запросу»
/// — на месте «Применить», «Отбросить» и «Вернуть прежний».
Rect ai_video_file(const Rect& area = ai_area());
Rect ai_video_pick(const Rect& area = ai_area());
Rect ai_video_thumb(const Rect& area = ai_area());
Rect ai_video_start(const Rect& area = ai_area());
Rect ai_video_start_minus(const Rect& area = ai_area());
Rect ai_video_start_plus(const Rect& area = ai_area());
Rect ai_video_length(const Rect& area = ai_area());
Rect ai_video_length_minus(const Rect& area = ai_area());
Rect ai_video_length_plus(const Rect& area = ai_area());
Rect ai_video_frames(const Rect& area = ai_area());
Rect ai_video_game(const Rect& area = ai_area());
Rect ai_video_timeline(const Rect& area = ai_area());
Rect ai_video_state(const Rect& area = ai_area());
Rect ai_video_note(const Rect& area = ai_area());

// ---- Редактор темы (D-51): список ролей слева, цвет роли справа ----
inline constexpr int kEditorW = 760;
inline constexpr int kEditorH = 560;
inline constexpr int kEditorRowH = 26;  ///< шаг строк списка ролей
inline constexpr int kEditorRows = 16;  ///< строк списка на панели сразу
Rect theme_editor_panel();
/// Список ролей целиком: колёсико над ним листает список.
Rect theme_editor_list();
/// Строка списка: visible — видимая строка, 0…kEditorRows − 1.
Rect theme_editor_row(int visible);
/// Полоса прокрутки списка.
Rect theme_editor_track();
/// Образец цвета выбранной роли.
Rect theme_editor_sample();
/// Ползунок канала channel (0 — красный, 1 — зелёный, 2 — синий,
/// 3 — непрозрачность): подпись сверху, полоса — его место щелчка.
Rect theme_editor_label(int channel);
Rect theme_editor_slider(int channel);
/// «Как в основе»: цвет роли из встроенной темы.
Rect theme_editor_reset();
Rect theme_editor_save();
Rect theme_editor_cancel();

// ---- Страница сценария (D-90) ----
inline constexpr int kPageW = 760;
inline constexpr int kPageH = 590;  ///< с «О сценарии» (D-102) — почти во всё окно
inline constexpr int kPageBest = 10;  ///< лучших замеров на странице
inline constexpr int kPageRows = 12;  ///< замеров сценария сразу; больше — листаются
Rect page_panel();
/// «О сценарии» (D-102) под параметрами: строка сложности, меток, версии и
/// автора, ниже — описание игрока до трёх строк.
Rect page_about();
/// Рекорд и среднее за N — две строки под «О сценарии».
Rect page_stats();
/// «▶ Реплей рекорда» — правее рекорда.
Rect page_replay();
/// Лучший замер i (0…kPageBest − 1) — левый столбец.
Rect page_best_row(int i);
/// Видимый замер сценария i (0…kPageRows − 1), свежие сверху, — правый
/// столбец.
Rect page_run_row(int i);
/// Полоса прокрутки замеров — справа от них.
Rect page_track();
/// Реплеи сценария (D-95): «▶» и «☆/★» у видимого замера i — в конце его
/// строки; «Все» (0) и «Избранные» (1) — над замерами справа;
/// «Хранить последних» с «−»/«+» — под замерами.
Rect page_run_play(int i);
Rect page_run_star(int i);
Rect page_filter(int tab);
Rect page_keep();
Rect page_keep_minus();
Rect page_keep_plus();
/// Составной сценарий (D-97): «◀»/«▶» — набор этапа, чью статистику
/// показывает страница, — по краям строки параметров; итог сценария —
/// под лучшими замерами.
Rect page_set_prev();
Rect page_set_next();
Rect page_totals();
/// «Экспорт» сценария в файл (D-97) — в правом верхнем углу страницы.
Rect page_export();

// ---- «Здоровье» (D-88, D-96) ----
inline constexpr int kHealthW = 760;
inline constexpr int kHealthH = 540;
Rect health_panel();
/// Слева — оценка, справа — управление.
Rect health_report_area();
Rect health_controls_area();
/// Протокол оценки и замера: «3 мин» (0) и «10 мин» (1).
Rect health_tab(int i);
Rect health_start();
/// «Опрос перед замером: ON/OFF» (D-96).
Rect health_survey_toggle();
Rect health_new_series();
/// Год рождения (D-88): −10, −1, +1, +10 и «Убрать» (i = 0…4).
inline constexpr int kBirthButtons = 5;
Rect health_birth(int i);
/// Опрос перед замером: строки — сон, сонливость, кофеин, алкоголь,
/// «нездоровится»; у первых двух — «−»/«+»; кнопки «Начать» (0) и
/// «Пропустить» (1).
inline constexpr int kSurveyRows = 5;
Rect survey_panel();
Rect survey_row(int i);
Rect survey_minus(int i);
Rect survey_plus(int i);
Rect survey_button(int i);

// ---- История и профили ----
inline constexpr int kHistoryW = 760;  ///< строка замера Mono с полем — до ~75 знаков (D-43, D-52)
inline constexpr int kHistoryH = 460;
inline constexpr int kHistoryRows = 8;  ///< замеров на панели сразу: меры и параметры
Rect history_panel();
/// Видимый замер i (0…kHistoryRows − 1), свежие сверху: две строки — меры
/// и параметры (D-38). Замеров больше — листаются.
Rect history_row(int i);
/// Полоса прокрутки истории — справа от замеров.
Rect history_track();
Rect history_export();
/// Вкладки «Истории»: 0 — замеры, 1 — все наборы параметров с рекордом и
/// средним (D-90); у наборов строки — те же history_row.
Rect history_tab(int i);
inline constexpr int kAchievementsW = 560;
inline constexpr int kAchievementsH = 470;
Rect achievements_panel();
inline constexpr int kProfilesW = 360;
inline constexpr int kProfilesH = 320;
Rect profiles_panel();
/// Строка профиля number (1…4).
Rect profile_row(int number);

// ---- Туториал первого запуска ----
inline constexpr int kTutorialW = 480;
inline constexpr int kTutorialH = 220;
Rect tutorial_panel();

}  // namespace aim::core
