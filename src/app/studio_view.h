#pragma once

// «Конструктор» (D-110) на холсте app/canvas.h — во всё окно: полоса
// вкладок и кнопок, окна раскладки (рамка, заголовок, «—», содержимое),
// разделители и ярлыки свёрнутых. Что открыто и где — core/studio_screen.h.

#include "app/canvas.h"
#include "app/wizard_preview.h"
#include "core/ai_panel.h"
#include "core/palette.h"
#include "core/scenario_replays.h"
#include "core/studio_screen.h"
#include "core/target.h"

namespace aim::app {

/// Экран «Конструктора»; mouse — курсор: что под ним, подсвечено; ai —
/// окно «Нейросеть», doomed — реплеи своего, чьё удаление ждёт второго
/// щелчка (D-87), preview — показ окна «Предпросмотр» в момент now.
void render_studio(Canvas& c, const core::Theme& th, const core::StudioScreen& screen,
                   const core::AiPanel& ai, const core::ScenarioReplays& doomed,
                   WizardPreview& preview, core::Vec2 mouse, core::Nanoseconds now);

}  // namespace aim::app
