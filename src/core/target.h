#pragma once

// Цель замера (docs/ARCHITECTURE.md, §2). Правила — из опций замера
// (core/measure.h, D-37):
//
//   * время — абсолютное на часах программы: радиус и попадание считаются
//     на момент щелчка, а не обработки (AUD-03);
//   * координаты вещественные, движущаяся цель отскакивает по своему
//     радиусу и выше HUD (AUD-04, AUD-18);
//   * засчитать можно только показанную цель: реакция — от первого
//     показанного кадра с ней (D-12).

#include <optional>
#include <span>

#include "core/latency.h"
#include "core/measure.h"
#include "core/mouse.h"
#include "core/random.h"
#include "core/time.h"

namespace aim::core {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;

    friend bool operator==(const Vec2&, const Vec2&) = default;
};

/// Итог щелчка по цели.
struct HitInfo {
    bool under = false;  ///< точка — на показанной живой цели, кнопка любая
    bool hit = false;  ///< попадание — нужной кнопкой или по бомбе любой
    bool bomb = false;  ///< щелчок по бомбе
    double accuracy = 0.0;  ///< точность попадания 1 − расстояние/радиус, 0…1
};

/// Кнопка, которой берётся цель цвета color (D-55).
constexpr MouseButton button_of_color(int color) {
    switch (color) {
        case 1: return MouseButton::Right;
        case 2: return MouseButton::X1;
        case 3: return MouseButton::X2;
        default: return MouseButton::Left;
    }
}

class Target {
public:
    /// Новая цель в момент now на поле rules.field. avoid — центры прежней
    /// цели и остальных целей на поле (D-56): новая — не ближе двух своих
    /// радиусов к каждому, до kSpawnAttempts попыток. allow_bomb — можно ли
    /// этой цели быть бомбой (не из первых целей замера; правила решают
    /// сами).
    ///
    /// Порядок обращений к rng (для тестов): unit — масштаб; between x, y —
    /// место, по паре на попытку; between(0, цветов − 1) — цвет (кнопки по
    /// цвету); unit — бомба (если правила и allow_bomb разрешают); unit —
    /// направление и between — скорость (движение).
    static Target spawn_apart(const TargetRules& rules, int max_radius, std::span<const Vec2> avoid,
                              bool allow_bomb, Nanoseconds now, Random& rng);
    /// То же с одной прежней целью prev.
    static Target spawn(const TargetRules& rules, int max_radius, Vec2 prev, bool allow_bomb,
                        Nanoseconds now, Random& rng) {
        return spawn_apart(rules, max_radius, std::span<const Vec2>(&prev, 1), allow_bomb, now,
                           rng);
    }

    /// Радиус в момент t: растущей цели — треугольник 0 → пик → 0 за жизнь,
    /// остальным — пик; до появления и после жизни — 0.
    [[nodiscard]] double radius_at(Nanoseconds t) const;
    /// Радиус на экране в момент t — целые пиксели, как рисует программа: 0 —
    /// цель не нарисована (растущая — первые и последние миллисекунды жизни).
    [[nodiscard]] int drawn_radius(Nanoseconds t) const;
    [[nodiscard]] bool alive_at(Nanoseconds t) const { return t < expires_at_; }

    /// Щелчок кнопкой button в точку p в момент t. Цель засчитывается, только
    /// если показана к моменту t и ещё жива.
    [[nodiscard]] HitInfo hit(Vec2 p, MouseButton button, Nanoseconds t) const;

    /// Очки за попадание с множителем серии: round(13 / масштаб × mult),
    /// половина — к чётному, как у образца.
    [[nodiscard]] int points(double multiplier) const;

    /// Движение: сдвиг за dt; от края окна и HUD отскакивает по своему радиусу.
    void move(Nanoseconds dt);

    /// Наведение: курсор за dt до момента now. На цели — в её радиусе в now,
    /// как у образца, — наводка копится, вне — тает вдвое быстрее; true —
    /// набрано удержание (hold), цель засчитана.
    bool hover(Vec2 cursor, Nanoseconds dt, Nanoseconds now);
    /// Сколько держать курсор на цели: kTrackingHoldShare её жизни, но не
    /// дольше kTrackingHold (D-63).
    [[nodiscard]] Nanoseconds hold() const;

    /// Кадр, нарисованный на момент frame_time, показан в presented_at: если
    /// цель в нём нарисована впервые (drawn_radius) — отсюда реакция (D-12),
    /// а строки нарисованного круга — строки стимула для вычета вывода кадра
    /// (D-75).
    void mark_shown(Nanoseconds frame_time, Nanoseconds presented_at);

    [[nodiscard]] Vec2 center() const { return center_; }
    [[nodiscard]] Vec2 velocity() const { return velocity_; }
    [[nodiscard]] double size_factor() const { return size_factor_; }
    [[nodiscard]] int peak_radius() const { return peak_radius_; }
    /// 0 — синяя (ЛКМ); по цвету — 1 красная (ПКМ), 2 зелёная (кнопка 4),
    /// 3 жёлтая (кнопка 5) (D-55).
    [[nodiscard]] int color() const { return color_; }
    [[nodiscard]] bool is_bomb() const { return bomb_; }
    [[nodiscard]] Nanoseconds spawned_at() const { return spawned_at_; }
    [[nodiscard]] Nanoseconds expires_at() const { return expires_at_; }
    [[nodiscard]] std::optional<Nanoseconds> shown_at() const { return shown_at_; }
    /// Строки круга в кадре, где цель показана впервые (D-75).
    [[nodiscard]] Rows shown_rows() const { return shown_rows_; }
    /// Наведение: накопленная наводка.
    [[nodiscard]] Nanoseconds hover_progress() const { return hover_; }

private:
    TargetRules rules_;
    Vec2 center_;
    Vec2 velocity_;  // px/с
    double size_factor_ = 1.0;
    int peak_radius_ = 0;
    int color_ = 0;
    bool bomb_ = false;
    Nanoseconds spawned_at_ = 0;
    Nanoseconds expires_at_ = 0;
    std::optional<Nanoseconds> shown_at_;
    Rows shown_rows_;
    Nanoseconds hover_ = 0;
};

}  // namespace aim::core
