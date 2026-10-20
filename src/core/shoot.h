#pragma once

// Калибровка съёмкой телефоном (D-89, способ 2): экран съёмки — тёмное
// окно, по нажатию кнопки мыши — белая вспышка с номером. Камера 240 к/с
// мерит цепочку целиком: нажатие → отчёт мыши → программа → кадр со
// вспышкой → вывод → свет. Программа видит её часть: от метки щелчка до
// показа кадра со вспышкой, вывод кадра (D-75, если известен) и опрос
// мыши — её она и вычитает; остаток — поправка набора (мышь и монитор),
// та же, что в реакции не видна. Двойного вычета нет.

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "core/latency.h"
#include "core/screen.h"
#include "core/time.h"

namespace aim::core {

/// Вспышка горит столько; вспышек за съёмку — не больше kMaxShots.
inline constexpr Nanoseconds kFlashTime = ms(150);
inline constexpr int kMaxShots = 10;
/// Замедленная съёмка: кадров в секунду; вспышек с введёнными кадрами для
/// поправки — не меньше kMinShots; разброс больше kMaxSpreadFrames кадров —
/// переснять.
inline constexpr double kCameraFps = 240.0;
inline constexpr int kMinShots = 3;
inline constexpr int kMaxSpreadFrames = 2;
/// Кадров съёмки на вспышку — до этого.
inline constexpr int kMaxShotFrames = 120;

/// Вспышка: щелчок, показ кадра с ней и вывод этого кадра.
struct Shot {
    Nanoseconds click = 0;
    std::optional<Nanoseconds> presented;
    std::optional<Nanoseconds> display;

    friend bool operator==(const Shot&, const Shot&) = default;
};

class Shoot {
public:
    /// Экран съёмки с полем field (строки вспышки — всё поле).
    explicit Shoot(Field field = {}) : field_(field) {}

    /// Нажатие в t: новая вспышка; пока горит прежняя или вспышек
    /// kMaxShots — ничего.
    void click(Nanoseconds t);
    /// Кадр на момент now — со вспышкой; номер горящей с 1, нет — 0.
    [[nodiscard]] bool flash_lit(Nanoseconds now) const;
    [[nodiscard]] int flash_number(Nanoseconds now) const;
    /// Кадр, нарисованный на frame_time, показан в presented_at: первый со
    /// вспышкой — её показ.
    void frame_presented(Nanoseconds frame_time, Nanoseconds presented_at);
    /// Вывод кадра (D-75): у кадра со вспышкой — её вывод; true — пригодился.
    bool frame_displayed(const FrameDisplay& display);

    [[nodiscard]] const std::vector<Shot>& shots() const { return shots_; }
    /// Что видит программа у каждой вспышки, мс: от щелчка до показа, вывод
    /// кадра (если известен) и опрос input_delay; вспышка без показа — пусто.
    [[nodiscard]] std::vector<std::optional<double>> visible_ms(Nanoseconds input_delay) const;

private:
    Field field_;
    std::vector<Shot> shots_;
};

/// Поправка по съёмке, мс: frames — кадров на видео от нажатия до вспышки
/// у вспышек по порядку (0 — не введено); пары с кадрами и видимой частью —
/// не меньше kMinShots: медиана (кадры · 1000 / fps − видимое), не меньше
/// нуля; иначе пусто.
[[nodiscard]] std::optional<double> camera_correction(
    std::span<const std::optional<double>> visible, std::span<const int> frames,
    double fps = kCameraFps);
/// Разброс введённых кадров: наибольшее минус наименьшее; не введено — 0.
[[nodiscard]] int frames_spread(std::span<const int> frames);

}  // namespace aim::core
