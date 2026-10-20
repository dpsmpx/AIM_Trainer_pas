// Задержки оборудования, которые программа меряет сама (D-75): момент
// света по развёртке и период опроса мыши.

#include "core/latency.h"

#include <gtest/gtest.h>

#include <vector>

namespace aim::core {
namespace {

// 1920×1080 при 60 Гц: 1125 строк в кадре, строка — 14 814,8 нс.
constexpr Nanoseconds kPeriod = 16'666'667;
constexpr Scanout kScan{
    .vblank = ms(1000), .period = kPeriod, .total_rows = 1125, .active_rows = 1080};

Nanoseconds lines(double n) {
    return static_cast<Nanoseconds>(n * static_cast<double>(kPeriod) / 1125.0);
}

TEST(Latency, UnknownScanLightsAtOut) {
    const FrameDisplay d{.presented_at = ms(990), .out_at = ms(1000)};
    EXPECT_EQ(lit_at(d, {.top = 500, .bottom = 600}), ms(1000));
    EXPECT_EQ(display_delay(d, {.top = 500, .bottom = 600}), ms(10));
}

TEST(Latency, FrameOnRefreshLightsWhenBeamReachesStimulus) {
    // Кадр выведен на обновлении: луч с верха — до строки 540 идёт 540 строк.
    const FrameDisplay d{.presented_at = ms(995), .out_at = ms(1000), .scan = kScan};
    EXPECT_NEAR(static_cast<double>(lit_at(d, {.top = 540, .bottom = 560})),
                static_cast<double>(ms(1000) + lines(540)), 1.0);
    // Стимул у верха — сразу.
    EXPECT_EQ(lit_at(d, {.top = 0, .bottom = 1080}), ms(1000));
    // Через одно обновление — то же место луча.
    const FrameDisplay later{.presented_at = ms(1010), .out_at = ms(1000) + kPeriod, .scan = kScan};
    EXPECT_NEAR(static_cast<double>(lit_at(later, {.top = 540, .bottom = 560})),
                static_cast<double>(ms(1000) + kPeriod + lines(540)), 1.0);
}

TEST(Latency, TornFrameLightsAtBeamOrNextPass) {
    // Кадр посреди развёртки: луч на строке 600.
    const Nanoseconds out = ms(1000) + lines(600) + 1;
    const FrameDisplay d{.presented_at = out, .out_at = out, .scan = kScan};
    // Луч в стимуле — свет сразу.
    EXPECT_EQ(lit_at(d, {.top = 500, .bottom = 700}), out);
    // Стимул ниже луча — в этом проходе, через 200 строк.
    EXPECT_NEAR(static_cast<double>(lit_at(d, {.top = 800, .bottom = 900})),
                static_cast<double>(out + lines(200)), 2.0);
    // Стимул выше — в следующем: до конца кадра 525 строк и ещё 100.
    EXPECT_NEAR(static_cast<double>(lit_at(d, {.top = 100, .bottom = 200})),
                static_cast<double>(out + lines(625)), 2.0);
}

TEST(Latency, OutBeforeReferenceRefreshCountsFromThePreviousOne) {
    // Обновление-отсчёт позже out_at: фаза — от предыдущего.
    const Scanout scan{
        .vblank = ms(1000) + kPeriod, .period = kPeriod, .total_rows = 1125, .active_rows = 1080};
    const FrameDisplay d{.presented_at = ms(1000), .out_at = ms(1000), .scan = scan};
    EXPECT_NEAR(static_cast<double>(lit_at(d, {.top = 300, .bottom = 310})),
                static_cast<double>(ms(1000) + lines(300)), 2.0);
}

TEST(Latency, RowsMapToScreenAndOffScreenLightsAtOut) {
    // Окно с 100-й строки экрана, логический пиксель — 1,5 строки.
    const FrameDisplay d{.presented_at = ms(1000),
                         .out_at = ms(1000),
                         .scan = kScan,
                         .row_offset = 100,
                         .row_scale = 1.5};
    EXPECT_NEAR(static_cast<double>(lit_at(d, {.top = 0, .bottom = 10})),
                static_cast<double>(ms(1000) + lines(100)), 2.0);
    // Стимул вне видимых строк — самый ранний свет.
    EXPECT_EQ(lit_at(d, {.top = 800, .bottom = 900}), ms(1000));
    const FrameDisplay above{.presented_at = ms(1000),
                             .out_at = ms(1000),
                             .scan = kScan,
                             .row_offset = -500,
                             .row_scale = 1.0};
    EXPECT_EQ(lit_at(above, {.top = 0, .bottom = 100}), ms(1000));
    // Стимул частью над экраном — с верхней видимой строки.
    EXPECT_EQ(lit_at(above, {.top = 450, .bottom = 600}), ms(1000));
}

std::vector<Nanoseconds> gaps(Nanoseconds base, std::size_t count) {
    std::vector<Nanoseconds> out;
    for (std::size_t i = 0; i < count; ++i) {
        // Дрожание ±10 % и каждый пятый — опросы без движения (вдвое-втрое).
        const Nanoseconds jittered = base - base / 10 + base / 10 * (i % 3);
        out.push_back(i % 5 == 4 ? base * (2 + i % 2) : jittered);
    }
    return out;
}

TEST(Latency, PollingPeriodSnapsToStandardUsbPeriods) {
    EXPECT_EQ(polling_period(gaps(ms(1), 300)), ms(1));
    EXPECT_EQ(polling_period(gaps(ms(8), 300)), ms(8));
    EXPECT_EQ(polling_period(gaps(125'000, 300)), Nanoseconds{125'000});
    EXPECT_EQ(polling_period(gaps(ms(2), 300)), ms(2));
}

TEST(Latency, PollingPeriodNeedsSamplesAndIgnoresPauses) {
    EXPECT_EQ(polling_period(gaps(ms(1), kMinPollingSamples - 1)), std::nullopt);
    std::vector<Nanoseconds> with_pauses = gaps(ms(1), 300);
    // Паузы мыши — не опрос: длинные промежутки не в счёт.
    for (int i = 0; i < 1000; ++i)
        with_pauses.push_back(ms(50));
    EXPECT_EQ(polling_period(with_pauses), ms(1));
    // Между стандартными — меньший (D-75: при сомнении — меньше).
    EXPECT_EQ(polling_period(std::vector<Nanoseconds>(300, 1'400'000)), ms(1));
    EXPECT_EQ(polling_delay(ms(1)), Nanoseconds{500'000});
}

TEST(Latency, DescribeDeductionForJournal) {
    EXPECT_EQ(describe_deduction(7.8, 25, 26, 0.5),
              "вычет: вывод кадра 7.80 мс (у 25 из 26 реакций), опрос мыши 0.50 мс");
    EXPECT_EQ(describe_deduction(3.0, 4, 5, 0.5, true),
              "вычет: вывод звука 3.00 мс (у 4 из 5 реакций), опрос мыши 0.50 мс");
}

}  // namespace
}  // namespace aim::core
