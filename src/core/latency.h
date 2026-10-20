#pragma once

// Задержки оборудования, которые программа меряет сама (D-75): вывод кадра
// на экран и опрос мыши. Здесь — только расчёт: статистику кадров и строки
// монитора даёт платформа (platform/display_timing.h), промежутки отчётов
// мыши — поток сырого ввода (platform/raw_mouse.h). Правило D-75 «при
// сомнении — меньше»: неизвестное — ноль, момент света — самый ранний из
// возможных.

#include <cstddef>
#include <optional>
#include <span>
#include <string>

#include "core/time.h"

namespace aim::core {

/// Развёртка монитора: обновления идут с периодом period, одно из них
/// начинается в vblank; в кадре total_rows строк, из них active_rows видимых.
/// Видимые строки считаются идущими сверху вниз сразу от начала обновления —
/// без гасящего промежутка впереди: так свет никогда не позже настоящего.
struct Scanout {
    Nanoseconds vblank = 0;
    Nanoseconds period = 0;
    int total_rows = 0;
    int active_rows = 0;

    [[nodiscard]] bool known() const {
        return period > 0 && active_rows > 0 && total_rows >= active_rows;
    }

    friend bool operator==(const Scanout&, const Scanout&) = default;
};

/// Кадр, отданный на показ в presented_at, выведен на экран: с out_at (не
/// раньше presented_at) новая картинка идёт на экран — с обновления, на
/// котором кадр выведен, или сразу, посреди развёртки. Строка развёртки у
/// строки поля замера y — row_offset + y · row_scale.
struct FrameDisplay {
    Nanoseconds presented_at = 0;
    Nanoseconds out_at = 0;
    Scanout scan{};  ///< неизвестна — свет с out_at
    double row_offset = 0.0;
    double row_scale = 1.0;

    friend bool operator==(const FrameDisplay&, const FrameDisplay&) = default;
};

/// Строки стимула на поле замера, логические пиксели сверху вниз.
struct Rows {
    double top = 0.0;
    double bottom = 0.0;

    friend bool operator==(const Rows&, const Rows&) = default;
};

/// Когда свет нового кадра впервые дошёл до строк стимула: первый проход
/// луча по ним с out_at. Луч уже в них — out_at; развёртка неизвестна или
/// стимул вне экрана — out_at.
[[nodiscard]] Nanoseconds lit_at(const FrameDisplay& display, Rows rows);

/// Вывод кадра у стимула: от метки показа до света.
[[nodiscard]] Nanoseconds display_delay(const FrameDisplay& display, Rows rows);

/// Стандартные периоды опроса USB: 0,125 · 2^k мс, от 8000 до 125 Гц.
inline constexpr Nanoseconds kMinPollingPeriod = 125'000;
inline constexpr Nanoseconds kMaxPollingPeriod = ms(8);
/// Сколько промежутков нужно для оценки периода.
inline constexpr std::size_t kMinPollingSamples = 200;
/// Промежутки между отчётами движения длиннее — пауза мыши, не опрос.
inline constexpr Nanoseconds kMaxPollingGap = ms(12);

/// Период опроса мыши по промежуткам между отчётами движения одной мыши:
/// 10-й процентиль промежутков не длиннее kMaxPollingGap — короткие идут
/// подряд по опросу, длинные — опросы без движения, — и наибольший
/// стандартный период не длиннее 1,3 этого процентиля (при сомнении —
/// меньше). Меньше kMinPollingSamples промежутков — пусто.
[[nodiscard]] std::optional<Nanoseconds> polling_period(std::span<const Nanoseconds> intervals);

/// Вычет опроса: нажатие ждёт ближайшего опроса — в среднем полпериода.
[[nodiscard]] constexpr Nanoseconds polling_delay(Nanoseconds period) {
    return period / 2;
}

/// Сводка для журнала и отладочного заголовка: «вычет: вывод кадра 7.80 мс
/// (у 25 из 26 реакций), опрос 0.50 мс»; у замера на звук (sound, D-85) —
/// «вывод звука».
[[nodiscard]] std::string describe_deduction(double display_ms, int display_hits, int hits,
                                             double input_ms, bool sound = false);

}  // namespace aim::core
