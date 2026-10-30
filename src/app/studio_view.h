#pragma once

// «Конструктор» (D-110) на холсте app/canvas.h — во всё окно: полоса
// вкладок и кнопок, окна раскладки (рамка, заголовок, «—», содержимое),
// разделители и ярлыки свёрнутых. Что открыто и где — core/studio_screen.h.

#include "app/canvas.h"
#include "core/palette.h"
#include "core/studio_screen.h"
#include "core/target.h"

namespace aim::app {

/// Экран «Конструктора»; mouse — курсор: что под ним, подсвечено.
void render_studio(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                   core::Vec2 mouse);

}  // namespace aim::app
