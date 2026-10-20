// Калибровка второй мышью (D-89, способ 3): выбор мыши-датчика, период её
// опроса, смены полос и поправка монитора — на записанных отчётах.

#include "core/sensor.h"

#include <gtest/gtest.h>

#include <cstdint>

#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

constexpr Nanoseconds kT0 = ms(1'000);
constexpr std::uint64_t kSensorMouse = 7;
constexpr std::uint64_t kMainMouse = 3;

RawReport motion(Nanoseconds t, std::uint64_t device = kSensorMouse) {
    return {.time = t, .device = device, .dx = 1, .dy = 0, .pressed = false};
}

// Датчик выбран нажатием, поводили им с опросом 1000 Гц — смены ждут
// Пробела; промежутки смен — по 300 мс.
Sensor placed(ScriptedRandom& rng) {
    Sensor s({.w = 800, .h = 600}, rng);
    s.report({.time = kT0, .device = kSensorMouse, .dx = 0, .dy = 0, .pressed = true});
    for (int i = 1; i <= 250; ++i)
        s.report(motion(kT0 + ms(static_cast<std::uint64_t>(i))));
    return s;
}

TEST(Sensor, ChoosesThePressedMouseAndMeasuresItsPolling) {
    ScriptedRandom rng;
    Sensor s({.w = 800, .h = 600}, rng);
    EXPECT_EQ(s.step(), SensorStep::Choose);
    s.report(motion(kT0, kMainMouse));
    EXPECT_EQ(s.step(), SensorStep::Choose) << "движение мышь не выбирает";
    s.report({.time = kT0, .device = kSensorMouse, .dx = 0, .dy = 0, .pressed = true});
    EXPECT_EQ(s.step(), SensorStep::Poll);
    EXPECT_EQ(s.device(), kSensorMouse);
    // Отчёты другой мыши — мимо; датчика — по опросу 1000 Гц.
    for (int i = 1; i <= 250; ++i) {
        s.report(motion(kT0 + ms(static_cast<std::uint64_t>(i)) + 1, kMainMouse));
        s.report(motion(kT0 + ms(static_cast<std::uint64_t>(i))));
    }
    EXPECT_EQ(s.step(), SensorStep::Place);
    EXPECT_EQ(s.period(), ms(1));
    // Смены — только после Пробела; полосы сдвигаются на каждой.
    rng.ints({300, 300});
    s.begin(kT0 + ms(400));
    EXPECT_EQ(s.step(), SensorStep::Flips);
    ASSERT_EQ(s.flips().size(), static_cast<std::size_t>(kSensorFlips));
    EXPECT_EQ(s.flips()[0].at, kT0 + ms(400) + kSensorStartDelay);
    EXPECT_EQ(s.flips()[1].at - s.flips()[0].at, ms(300));
    EXPECT_FALSE(s.shifted(s.flips()[0].at - 1));
    EXPECT_TRUE(s.shifted(s.flips()[0].at));
    EXPECT_FALSE(s.shifted(s.flips()[1].at));
    EXPECT_EQ(s.flips_done(s.flips()[1].at), 2);
    s.update(s.flips().back().at + kSensorMaxGap + kSensorTimeout);
    EXPECT_EQ(s.step(), SensorStep::Flips);
    s.update(s.flips().back().at + kSensorMaxGap + kSensorTimeout + 1);
    EXPECT_EQ(s.step(), SensorStep::Done);
}

TEST(Sensor, CorrectionIsMedianOfReportAfterShowMinusOutputAndHalfPolling) {
    // Показ — через 2 мс после смены, вывод до строк квадрата — 5 мс, датчик
    // замечает через 25 мс: 25 − 5 − 0,5 = 19,5 мс.
    ScriptedRandom rng;
    Sensor s = placed(rng);
    ASSERT_EQ(s.step(), SensorStep::Place);
    s.begin(kT0 + ms(500));
    for (const SensorFlip f : s.flips()) {
        const Nanoseconds shown = f.at + ms(2);
        s.frame_presented(f.at, shown);
        EXPECT_TRUE(s.frame_displayed({.presented_at = shown, .out_at = shown + ms(5)}));
        s.report(motion(shown + ms(25)));
        s.report(motion(shown + ms(26)));  // второй отчёт той же смены — не в счёт
    }
    EXPECT_EQ(s.seen(), kSensorFlips);
    EXPECT_DOUBLE_EQ(s.correction_ms().value_or(-1), 25.0 - 5.0 - 0.5);
}

TEST(Sensor, MovedLateOrTooFewFlipsAreNotCounted) {
    // Промежутки смен — по 450 мс: поздний отчёт одной смены не попадает в
    // тишину перед следующей.
    ScriptedRandom rng;
    Sensor s = placed(rng);
    for (int k = 1; k < kSensorFlips; ++k)
        rng.ints({450});
    s.begin(kT0 + ms(500));
    int i = 0;
    for (const SensorFlip f : s.flips()) {
        const Nanoseconds shown = f.at + ms(2);
        s.frame_presented(f.at, shown);
        if (i % 4 == 0) {
            s.report(motion(shown - ms(50)));  // мышь двигалась перед показом
            s.report(motion(shown + ms(20)));
        } else if (i % 4 != 3) {
            s.report(motion(shown + kSensorTimeout + 1));  // поздно — не замечена
        } else {
            s.report(motion(shown + ms(10)));
        }
        ++i;
    }
    EXPECT_EQ(s.seen(), kSensorFlips / 4);
    EXPECT_FALSE(s.correction_ms()) << "замеченных меньше kSensorMinSeen";
    // Без вывода кадра — весь отрезок «показ → отчёт» минус полпериода; не
    // меньше нуля.
    ScriptedRandom rng2;
    Sensor fast = placed(rng2);
    fast.begin(kT0 + ms(500));
    for (const SensorFlip f : fast.flips()) {
        fast.frame_presented(f.at, f.at);
        fast.report(motion(f.at + 1));
    }
    EXPECT_DOUBLE_EQ(fast.correction_ms().value_or(-1), 0.0);
}

TEST(Sensor, SquareIsInTheMiddleOfTheField) {
    const Rect r = sensor_square({.w = 1000, .h = 600});
    EXPECT_EQ(r.x1, 380);
    EXPECT_EQ(r.y1, 180);
    EXPECT_EQ(r.x2 - r.x1, kSensorSquare);
}

}  // namespace
}  // namespace aim::core
