#pragma once

// Калибровка второй мышью (D-89, способ 3; Casiez и др., 2015): оптическая
// мышь лежит датчиком на экране, под ней — полосы; программа сдвигает их на
// полосу и метит показ кадра со сдвигом, датчик видит новую картинку и мышь
// шлёт отчёт движения. От показа до отчёта — вывод кадра, отклик экрана,
// обработка датчика и ожидание его опроса: программа вычитает вывод (D-75,
// если известен) и полпериода опроса датчика — остаток и есть то, чего
// автоматика в мониторе не видит: поправка монитора набора. Кнопку мыши этот
// способ не меряет. Отчёты мышей различает свой поток сырого ввода (D-24) —
// только на Windows.

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "core/click_time.h"
#include "core/latency.h"
#include "core/layout.h"
#include "core/random.h"
#include "core/screen.h"
#include "core/time.h"

namespace aim::core {

/// Смен полос за замер; замеченных для поправки — не меньше kSensorMinSeen.
inline constexpr int kSensorFlips = 60;
inline constexpr int kSensorMinSeen = 20;
/// Между сменами — случайно kSensorMinGap…kSensorMaxGap: датчик не
/// подстроится под ритм; первая — через kSensorStartDelay после Пробела
/// (мышь успокоилась после руки).
inline constexpr Nanoseconds kSensorMinGap = ms(250);
inline constexpr Nanoseconds kSensorMaxGap = ms(450);
inline constexpr Nanoseconds kSensorStartDelay = ms(1000);
/// Отчёт позже показа на столько — смена не замечена; отчёт датчика за
/// kSensorQuiet до показа — мышь не лежала спокойно, смена не в счёт.
inline constexpr Nanoseconds kSensorTimeout = ms(200);
inline constexpr Nanoseconds kSensorQuiet = ms(100);
/// Полосы под мышью: квадрат стороной kSensorSquare px посреди поля, полоса
/// — kSensorStripe px; смена — сдвиг на полосу.
inline constexpr int kSensorSquare = 240;
inline constexpr int kSensorStripe = 6;

/// Шаг замера: выбрать мышь-датчик нажатием её кнопки, поводить ею (период
/// опроса), положить на квадрат, смены полос, готово.
enum class SensorStep : std::uint8_t { Choose, Poll, Place, Flips, Done };

/// Смена полос: когда по логике, показ кадра с ней и его вывод.
struct SensorFlip {
    Nanoseconds at = 0;
    std::optional<Nanoseconds> presented;
    std::optional<Nanoseconds> display;

    friend bool operator==(const SensorFlip&, const SensorFlip&) = default;
};

/// Квадрат полос посреди поля field.
[[nodiscard]] Rect sensor_square(Field field);

class Sensor {
public:
    /// Замер на поле field; промежутки смен — из rng (при Пробеле).
    Sensor(Field field, Random& rng) : field_(field), rng_(&rng) {}

    [[nodiscard]] SensorStep step() const { return step_; }
    /// Отчёт сырого ввода любой мыши: на шаге выбора нажатие — мышь-датчик;
    /// дальше идут только её отчёты — промежутки опроса и замеченные смены.
    void report(const RawReport& r);
    /// Пробел: на шаге «положи» — смены с now + kSensorStartDelay.
    void begin(Nanoseconds now);
    /// Время идёт: смены кончились и окно последней прошло — готово.
    void update(Nanoseconds now);
    /// Полосы на кадре now — сдвинуты: нечётное число смен уже было.
    [[nodiscard]] bool shifted(Nanoseconds now) const;
    /// Смен, которые уже были к now.
    [[nodiscard]] int flips_done(Nanoseconds now) const;
    /// Кадр, нарисованный на frame_time, показан в presented_at: первый со
    /// сменой — её показ.
    void frame_presented(Nanoseconds frame_time, Nanoseconds presented_at);
    /// Вывод кадра (D-75) со сменой — до строк квадрата; true — пригодился.
    bool frame_displayed(const FrameDisplay& display);

    [[nodiscard]] const std::vector<SensorFlip>& flips() const { return flips_; }
    /// Отчёт датчика, заметивший смену flip: первый в kSensorTimeout после
    /// показа; датчик слал отчёты за kSensorQuiet до показа (мышь двигалась)
    /// или показа нет — пусто.
    [[nodiscard]] std::optional<Nanoseconds> seen_at(const SensorFlip& flip) const;
    [[nodiscard]] std::optional<std::uint64_t> device() const { return device_; }
    /// Период опроса датчика по промежуткам его отчётов (polling_period);
    /// пока не набралось — пусто.
    [[nodiscard]] std::optional<Nanoseconds> period() const { return period_; }
    /// Замеченных смен: показ есть, отчёт — в окне, мышь лежала спокойно.
    [[nodiscard]] int seen() const;
    /// Поправка монитора, мс: медиана (отчёт − показ − вывод) у замеченных
    /// минус полпериода опроса датчика, не меньше нуля; замеченных меньше
    /// kSensorMinSeen — пусто.
    [[nodiscard]] std::optional<double> correction_ms() const;

private:
    Field field_;
    Random* rng_;
    SensorStep step_ = SensorStep::Choose;
    std::optional<std::uint64_t> device_;
    std::vector<Nanoseconds> gaps_;  // промежутки отчётов датчика на шаге опроса
    std::optional<Nanoseconds> last_motion_;
    std::optional<Nanoseconds> period_;
    std::vector<SensorFlip> flips_;
    std::vector<Nanoseconds> motions_;  // отчёты движения датчика на шаге смен
};

}  // namespace aim::core
