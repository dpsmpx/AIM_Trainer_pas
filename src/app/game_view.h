#pragma once

// Экраны замера на холсте app/canvas.h: отсчёт, кадр замера (цель или
// смена цвета окна, D-37), итог с параметрами, рекордом и средним за N
// (D-38) и тепловой картой промахов, реплей (D-39).

#include <string_view>

#include "app/canvas.h"
#include "app/effects.h"
#include "core/flow.h"
#include "core/game.h"
#include "core/palette.h"
#include "core/profile.h"
#include "core/replay.h"
#include "core/time.h"

namespace aim::app {

/// Отсчёт: title — имя сценария (core::run_title), опции, цифра,
/// «Приготовься!».
/// Экран съёмки калибровки (D-89): чёрное поле, по нажатию — белая
/// вспышка с номером; внизу — подсказка.
void render_shoot(Canvas& canvas, const core::Shoot& shoot, core::Field field,
                  core::Nanoseconds now);
/// Экран замера второй мышью (D-89): чёрное поле, посредине — квадрат
/// полос под мышь-датчик; под ним — что делать на этом шаге.
void render_sensor(Canvas& canvas, const core::Sensor& sensor, core::Field field,
                   core::Nanoseconds now);
void render_countdown(Canvas& canvas, const core::Theme& theme, const core::Flow& flow,
                      std::string_view title, core::Nanoseconds now);

/// Событие замера g — эффектами: вспышка попадания, реакция надписью у
/// замеров реакции (чистая, D-75), «Фальстарт», «Не та кнопка» (D-84).
/// Звук — у вызывающего.
void show_event(Effects& effects, const core::GameEvent& g, core::Stimulus stimulus,
                core::Field field, const core::Theme& th, core::Random& rng, core::Nanoseconds now);

/// Кадр замера без уведомления: след, цель или цвет окна, эффекты; с hud —
/// ещё панель мер, подсказка кнопок, серия (интерфейс замера, D-45); у 3D —
/// узоры набора textures (D-104).
void render_game(Canvas& canvas, const core::Theme& theme, const core::Game& game, Effects& effects,
                 const CursorTrail& trail, int fps, core::Nanoseconds now, bool hud = true,
                 core::TextureSet textures = core::TextureSet::None);

/// Итог замера: причина конца, имя сценария, параметры, меры, рекорд и
/// среднее за N его параметров, тепловая карта промахов, кнопки «Ещё раз», «В меню» и «Реплей»
/// (D-46); без уведомления. mouse — подсветка кнопки под курсором.
void render_game_over(Canvas& canvas, const core::Theme& theme, const core::Game& game,
                      const core::Flow& flow, const core::Profile& profile, core::Vec2 mouse,
                      core::Nanoseconds now);

/// Итог составного сценария (D-97): пройден ли, имя, этапы — мера и точность
/// последней попытки каждого, итог прохождения total и рекорд сценария
/// (new_record — этот итог и есть рекорд), кнопки «Ещё раз» и «В меню».
void render_scenario_over(Canvas& canvas, const core::Theme& theme, const core::ScenarioRun& run,
                          const core::ScenarioTotal& total, bool new_record,
                          const core::Profile& profile, const core::Flow& flow, core::Vec2 mouse,
                          core::Nanoseconds now);

/// Реплей: кадр замера из записи, курсор игрока, плашка «Реплей» с
/// именем сценария title и датой; в конце — как выйти: в меню или на итог
/// (back, D-46).
void render_replay(Canvas& canvas, const core::Theme& theme, const core::ReplayPlayer& replay,
                   std::string_view title, core::Screen back, Effects& effects,
                   const CursorTrail& trail, int fps, core::Nanoseconds now,
                   core::TextureSet textures = core::TextureSet::None);

}  // namespace aim::app
