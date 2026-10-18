#pragma once

// 3D-сцена (D-58, D-60, D-61) на холсте app/canvas.h: грани коробок
// сцены — плоские многоугольники цветов темы, видны только грани к игроку,
// обрезаны по ближней плоскости. Порядок: пол, края сцены, затем
// препятствия и противники от дальних к ближним по ближней точке коробки
// (порядок художника; коробки не пересекаются). Прицел — в центре поля.

#include "app/canvas.h"
#include "core/game.h"
#include "core/palette.h"
#include "core/time.h"

namespace aim::app {

/// Сцена замера game на момент now со взглядом game.view() и прицел.
void render_peek(Canvas& canvas, const core::Theme& theme, const core::Game& game,
                 core::Nanoseconds now);

}  // namespace aim::app
