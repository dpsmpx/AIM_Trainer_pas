#pragma once

// Панели поверх меню и туториал первого запуска на холсте app/canvas.h:
// справка, настройки, редактор сценария (D-37, D-65), редактор темы (D-51),
// рекорды сценариев (D-38, D-39), достижения, история, профили. Что открыто —
// core/menu.h, геометрия — core/layout.h; меню под панелями —
// app/menu_view.h.

#include <optional>
#include <string>
#include <string_view>

#include "app/canvas.h"
#include "app/player_files.h"
#include "core/hardware.h"
#include "core/layout.h"
#include "core/menu.h"
#include "core/palette.h"
#include "core/profile.h"
#include "core/theme_editor.h"

namespace aim::app {

/// Справка: видимые строки с прокрутки scroll и полоса прокрутки.
void render_help(Canvas& c, const core::Theme& th, int scroll);
/// Настройки; folder — папка сохранений (D-33).
/// Калибровка оборудования (D-89): имя набора, поправки и подсказки.
void render_calibration(Canvas& c, const core::Theme& th, const core::Menu& menu);
void render_settings(Canvas& c, const core::Theme& th, const core::Profile& profile,
                     std::string_view folder, const std::optional<core::HardwareSet>& hardware);
/// Редактор сценария (D-65): имя, заготовки, строки опций (D-37), кнопки.
void render_editor(Canvas& c, const core::Theme& th, const core::Menu& menu);
/// Мастер упражнения (D-101): вкладки шагов, вопрос, ответы плитками,
/// пояснение, строки шага и кнопки; предпросмотр — app/wizard_preview.h.
void render_wizard(Canvas& c, const core::Theme& th, const core::Menu& menu);
/// Каталог встроенных упражнений (D-105): фильтр и список слева, справа —
/// имя, сложность и метки, описание, этапы словами, кнопки; предпросмотр —
/// app/wizard_preview.h.
void render_catalog(Canvas& c, const core::Theme& th, const core::Profile& profile,
                    const core::Menu& menu);
/// Редактор темы (D-51): роли с образцами, цвет выбранной — ползунками;
/// th — тема из редактора: правки видны сразу.
void render_theme_editor(Canvas& c, const core::Theme& th, const core::ThemeEditor& e);
/// Страница сценария меню (D-90): рекорд, среднее за N, лучшие замеры и
/// все его замеры или избранные реплеи, у замеров с реплеем — «▶» и «☆/★»,
/// «Хранить последних» (D-95).
void render_page(Canvas& c, const core::Theme& th, const core::Profile& profile,
                 const PlayerFiles& files, const core::Menu& menu);
void render_achievements(Canvas& c, const core::Theme& th, const core::Profile& profile);
/// Замеры с параметрами или, sets, — все наборы с рекордом и «▶» (D-90), и
/// «Экспорт в CSV»; file_name — файл истории, scroll — первая видимая
/// строка от свежей.
void render_history(Canvas& c, const core::Theme& th, const core::Profile& profile,
                    const PlayerFiles& files, std::string_view file_name, bool sets, int scroll);
/// Профили; current — открытый.
void render_profiles(Canvas& c, const core::Theme& th, int current);
/// Туториал первого запуска: шаг step (0…kTutorialSteps − 1).
void render_tutorial(Canvas& c, const core::Theme& th, int step);
/// Плашка «Выйти из программы?» в центре окна (D-62): Enter — выход, Esc —
/// обратно в меню.
void render_quit(Canvas& c, const core::Theme& th);
/// Плашка «Удалить сценарий «…»?» (D-65): Enter — удалить, Esc — оставить.
void render_delete(Canvas& c, const core::Theme& th, std::string_view name,
                   const core::ScenarioReplays& replays);
/// «Здоровье» (D-88, D-96): слева — оценка последней сессии серии и
/// протокола вкладки, меры против нормы, неделя, тренд, причины, совет
/// врачу и пометка «не медицинский диагноз»; справа — вкладки, «Начать
/// замер», опрос, серия, год рождения и справка о возрасте.
void render_health(Canvas& c, const core::Theme& th, const core::Profile& profile,
                   const core::Menu& menu);
/// Опрос перед замером здоровья (D-96): ответы и «Начать», «Пропустить».
void render_survey(Canvas& c, const core::Theme& th, const core::Menu& menu);
/// Плашка «Начать новую серию?» (D-88): Enter — новая, Esc — прежняя.
void render_series_plate(Canvas& c, const core::Theme& th);

/// Фильтр над списком (D-102) в r: «Фильтр: » и all, сложность с меткой
/// или метка игрока; не «все» — справа, сколько подходит, shown из total.
void filter_bar(Canvas& c, const core::Theme& th, const core::Rect& r, const core::ListFilter& f,
                std::string_view all, int shown, int total);
/// Полоса прокрутки списка в track: first — первый видимый из total,
/// visible — сколько видно. Всё видно — полосы нет.
void list_bar(Canvas& c, const core::Theme& th, const core::Rect& track, int first, int visible,
              int total);
/// Метка сложности (D-102): кружки цвета сложности по её ступени — у
/// лёгкой один, у «эксперта» четыре — слева направо от x на высоте cy;
/// без сложности — ничего. Возвращает правый край метки (без неё — x).
int difficulty_mark(Canvas& c, const core::Theme& th, int x, int cy, core::Difficulty d,
                    int alpha = 255);
/// Строка не шире width шрифтом font: конец — «…».
std::string fit_text(Canvas& c, std::string_view s, int width, Font font = kText);
/// Нейросеть (D-98) в месте area (core::ai_area): запрос, настройки или
/// запись игры — что открыто.
void render_ai(Canvas& c, const core::Theme& th, const core::AiPanel& ai, const core::Rect& area);
/// Кнопки «−» и «+» строки с числом.
void steppers(Canvas& c, const core::Theme& th, const core::Rect& minus, const core::Rect& plus);
/// Имя заготовки i (kPresets) на языке интерфейса.
std::string_view preset_name(int i);

/// Путь, обрезанный слева до ширины width шрифтом kText: «…\Roaming\AimTrainer\».
std::string fit_path(Canvas& c, std::string_view prefix, std::string_view path, int width);

}  // namespace aim::app
