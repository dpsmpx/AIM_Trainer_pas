#pragma once

// 3D-сцена (D-58, D-60, D-61) на холсте app/canvas.h: грани коробок
// сцены — узором набора (D-104: клетками с координатами текстуры) или
// плоскими многоугольниками цветов темы; видны только грани к игроку,
// обрезаны по ближней плоскости. Порядок: пол, края сцены, затем
// препятствия и противники от дальних к ближним по ближней точке коробки
// (порядок художника; коробки не пересекаются). Прицел — в центре поля.

#include "app/canvas.h"
#include "core/game.h"
#include "core/palette.h"
#include "core/texture_art.h"
#include "core/time.h"

namespace aim::app {

/// Сцена замера game на момент now со взглядом game.view() и прицел; узоры
/// — набора textures (D-104).
void render_peek(Canvas& canvas, const core::Theme& theme, const core::Game& game,
                 core::Nanoseconds now, core::TextureSet textures = core::TextureSet::None);

}  // namespace aim::app
