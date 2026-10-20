// Тоны образца (core/tone.h): частоты и длительности Console.Beep, плавные
// края.

#include "core/tone.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <vector>

namespace aim::core {
namespace {

TEST(Tone, LengthFollowsDuration) {
    EXPECT_EQ(tone(kHitBeep, 48'000, 0.25F).size(), 1'440U);  // 30 мс
    EXPECT_EQ(tone(kGameOverBeep, 48'000, 0.25F).size(), 10'560U);
    EXPECT_TRUE(tone({.frequency_hz = 440, .duration_ms = 0}, 48'000, 0.25F).empty());
}

TEST(Tone, FrequencyByZeroCrossings) {
    // 1000 Гц за 30 мс — 30 периодов, 60 смен знака (±1 на краях).
    const std::vector<float> s = tone(kHitBeep, 48'000, 0.25F);
    int crossings = 0;
    for (std::size_t i = 1; i < s.size(); ++i)
        if ((s[i - 1] < 0) != (s[i] < 0)) ++crossings;
    EXPECT_NEAR(crossings, 60, 2);
}

TEST(Tone, QuietEdgesAndVolume) {
    const std::vector<float> s = tone(kMissBeep, 48'000, 0.25F);
    EXPECT_EQ(s.front(), 0.0F);
    EXPECT_LT(std::abs(s.back()), 0.01F);
    float peak = 0;
    for (const float v : s)
        peak = std::max(peak, std::abs(v));
    EXPECT_NEAR(peak, 0.25F, 0.01F);
}

TEST(Tone, StereoMiddleIsMonoSideIsLouderNearer) {
    // Признак 3D (D-86): шаги — со стороны выхода; тоны — посередине.
    const std::vector<float> mono{0.5F, -0.25F};
    EXPECT_EQ(stereo(mono), (std::vector<float>{0.5F, 0.5F, -0.25F, -0.25F}));
    const std::vector<float> left = stereo(mono, -0.5);
    EXPECT_FLOAT_EQ(left.at(0), 0.5F) << "ближний канал — как моно";
    EXPECT_FLOAT_EQ(left.at(1), 0.25F) << "дальний — тише";
    const std::vector<float> right = stereo(mono, 3.0);
    EXPECT_FLOAT_EQ(right.at(0), 0.0F) << "у края дальний молчит";
    EXPECT_FLOAT_EQ(right.at(1), 0.5F);
}

TEST(Tone, FootstepsAreThreeQuietThuds) {
    const std::vector<float> s = footsteps(48'000, 0.25F);
    const std::size_t gap = static_cast<std::size_t>(kFootstepGapMs) * 48;
    const std::size_t step = static_cast<std::size_t>(kFootstepMs) * 48;
    ASSERT_EQ(s.size(), gap * (kFootsteps - 1) + step);
    EXPECT_EQ(footsteps(48'000, 0.25F), s) << "шум — один и тот же";
    for (int k = 0; k < kFootsteps; ++k) {
        // Удар — громкий в начале, к концу затухает; между ударами тишина.
        float head = 0;
        float tail = 0;
        const std::size_t at = static_cast<std::size_t>(k) * gap;
        for (std::size_t i = 0; i < step / 4; ++i)
            head = std::max(head, std::abs(s.at(at + i)));
        for (std::size_t i = step * 3 / 4; i < step; ++i)
            tail = std::max(tail, std::abs(s.at(at + i)));
        EXPECT_GT(head, 0.02F) << k;
        EXPECT_LT(tail, head / 4) << k;
        if (k + 1 < kFootsteps) {
            EXPECT_EQ(s.at(at + step + 10), 0.0F) << k;
        }
    }
    float peak = 0;
    for (const float v : s)
        peak = std::max(peak, std::abs(v));
    EXPECT_LE(peak, 1.0F);
}

}  // namespace
}  // namespace aim::core
