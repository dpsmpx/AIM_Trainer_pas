#pragma once

// 3D-сцена выглядывания (D-58) на холсте app/canvas.h: грани коробок
// сцены — плоские многоугольники цветов темы, видны только грани к игроку,
// обрезаны по ближней плоскости. Сцена неподвижна, так что порядок
// отрисовки задан заранее: пол, дальняя стена, противник, стена с
// проходом. Прицел — в центре поля.

#include "app/canvas.h"
#include "core/game.h"
#include "core/palette.h"
#include "core/time.h"

namespace aim::app {

/// Сцена замера game на момент now со взглядом game.view() и прицел.
void render_peek(Canvas& canvas, const core::Theme& theme, const core::Game& game,
                 core::Nanoseconds now);

}  // namespace aim::app
