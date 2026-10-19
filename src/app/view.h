#pragma once

// Логическая раскладка в окне любого размера (D-50, D-52): меню, панели и
// итог — 800×600, отсчёт, замер и реплей — поле замера; масштаб — по
// меньшей стороне, поля — по бокам или сверху и снизу цветом очистки кадра;
// мышь SDL переводит в логические точки сама (docs/ARCHITECTURE.md, §4,
// §10).

#include <SDL3/SDL.h>

#include "app/text.h"
#include "core/screen.h"

namespace aim::app {

/// Раскладка logical — по нынешнему размеру окна рендера; знаки текста — в
/// пикселях экрана при её масштабе. Каждый кадр перед отрисовкой: экран и
/// окно могли смениться.
void fit_view(SDL_Renderer* renderer, Text& text, core::Field logical = {});

/// Масштаб логической раскладки в окне: по осям; окна ещё нет — 1.
SDL_FPoint view_scale(SDL_Renderer* renderer);

/// Поле замера окна (D-52): его пиксели — в логические по масштабу
/// монитора, не меньше 800×600.
core::Field window_field(SDL_Window* window, SDL_Renderer* renderer);

}  // namespace aim::app
