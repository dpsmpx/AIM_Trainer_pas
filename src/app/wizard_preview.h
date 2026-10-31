#pragma once

// Живой предпросмотр мастера упражнения (D-101) и окна «Предпросмотр»
// «Конструктора» (D-110): показ замера (core/demo.h) с опциями шага мастера,
// правимого варианта или записи каталога рисуется в текстуру поля и
// уменьшенно — в прямоугольник панели или окна.
// Эффекты попаданий — как в замере; звука нет.

#include <optional>

#include "app/canvas.h"
#include "app/effects.h"
#include "core/demo.h"
#include "core/layout.h"
#include "core/menu.h"
#include "core/palette.h"
#include "core/random.h"
#include "core/time.h"

namespace aim::app {

/// Начало генератора показа: тот же показ при тех же опциях и кадрах —
/// снимки обхода экранов не плывут.
inline constexpr std::uint64_t kPreviewSeed = 20261024;

class WizardPreview {
public:
    WizardPreview();

    /// Кадр меню: мастер или окно «Предпросмотр» «Конструктора» — показ их
    /// опций (сменились — заново), иначе показа нет.
    void update(const core::Menu& menu, const core::Theme& theme, core::Nanoseconds now);
    /// Показ — в r; показа нет или текстуры нет — подпись вместо него.
    void render(Canvas& canvas, const core::Theme& theme, const core::Rect& r,
                core::Nanoseconds now);

private:
    std::optional<core::Demo> demo_;
    Effects effects_;
    CursorTrail trail_;
    core::EngineRandom rng_;  // осколки эффектов
};

}  // namespace aim::app
