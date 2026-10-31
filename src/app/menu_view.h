#pragma once

// Главное меню на холсте app/canvas.h: наборы замера и «Свой набор» (D-37),
// плашка-превью, рекорд и среднее за N выбранного набора (D-38), график его
// последних замеров, кнопки внизу, частицы фона; панели поверх меню —
// app/panels_view.h. Что открыто и что выбрано — core/menu.h.

#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "app/canvas.h"
#include "app/player_files.h"
#include "app/toast.h"
#include "app/wizard_preview.h"
#include "core/menu.h"
#include "core/mouse.h"
#include "core/palette.h"
#include "core/particles.h"
#include "core/profile.h"
#include "core/random.h"
#include "core/time.h"

namespace aim::app {

/// Плавная кривая через точки — DrawSmoothCurve образца (кубические кривые
/// Безье, DrawBezierLine из Base.pas).
void draw_smooth_curve(Canvas& c, std::span<const IntPoint> pts, Pen pen);

class MenuView {
public:
    /// Меню показано: частицы заново, анимация — с нуля.
    void enter(core::Random& rng, core::Nanoseconds now);
    /// Кадр меню: частицы, часы анимации и предпросмотр мастера (D-101).
    void update(core::Nanoseconds now, const core::Menu& menu, const core::Theme& theme);
    /// Меню целиком: фон, частицы, плашка, кнопки наборов, описание,
    /// график, рекорд набора, кнопки внизу, открытая панель, туториал,
    /// уведомления — поверх всего (AUD-33).
    /// files — папка сохранений для настроек (D-33) и какие реплеи есть
    /// (D-39).
    void render(Canvas& canvas, Toasts& toasts, const core::Theme& theme, const core::Menu& menu,
                const core::Profile& profile, const PlayerFiles& files, core::Vec2 mouse,
                core::Nanoseconds now);

private:
    void render_particles(Canvas& canvas, const core::Theme& theme, const core::Profile& profile,
                          core::Vec2 mouse) const;
    /// Плашка-превью: заголовок title, анимация набора kind (kPresets).
    /// record — рекорд сценария на плашке (D-90), hint — подпись внизу;
    /// закреплённых нет — рекорда нет, подпись ведёт в «Конструктор».
    void render_plate(Canvas& canvas, const core::Theme& theme, std::string_view title, int kind,
                      std::string_view record, std::string_view hint, core::Vec2 mouse) const;

    WizardPreview preview_;  // живой предпросмотр мастера
    core::Particles particles_;
    double anim_ms_ = 0;  ///< MenuAnimTimer: время в меню, мс
    core::Nanoseconds last_ = 0;
};

}  // namespace aim::app
