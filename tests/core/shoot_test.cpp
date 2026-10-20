// Калибровка съёмкой телефоном (D-89, способ 2): вспышки экрана съёмки, что
// видит программа у каждой и поправка по кадрам с видео.

#include "core/shoot.h"

#include <gtest/gtest.h>

#include <optional>
#include <vector>

namespace aim::core {
namespace {

constexpr Nanoseconds kT0 = ms(1'000);

TEST(Shoot, FlashFollowsClickAndRecordsWhatTheProgramSees) {
    Shoot s({.w = 800, .h = 600});
    EXPECT_EQ(s.flash_number(kT0), 0);
    s.click(kT0 + ms(100));
    EXPECT_FALSE(s.flash_lit(kT0 + ms(99)));
    EXPECT_EQ(s.flash_number(kT0 + ms(100)), 1);
    EXPECT_TRUE(s.flash_lit(kT0 + ms(100) + kFlashTime - 1));
    EXPECT_FALSE(s.flash_lit(kT0 + ms(100) + kFlashTime));
    // Кадр до щелчка вспышку не показывает; первый со вспышкой — показ.
    s.frame_presented(kT0 + ms(95), kT0 + ms(97));
    s.frame_presented(kT0 + ms(104), kT0 + ms(106));
    s.frame_presented(kT0 + ms(110), kT0 + ms(112));
    ASSERT_EQ(s.shots().size(), 1U);
    EXPECT_EQ(s.shots()[0].presented, kT0 + ms(106));
    // Вывод кадра со вспышкой (D-75): свет — с начала обновления.
    EXPECT_FALSE(s.frame_displayed({.presented_at = kT0 + ms(112), .out_at = kT0 + ms(120)}));
    EXPECT_TRUE(s.frame_displayed({.presented_at = kT0 + ms(106), .out_at = kT0 + ms(110)}));
    const std::vector<std::optional<double>> v = s.visible_ms(ms(1) / 2);
    ASSERT_EQ(v.size(), 1U);
    EXPECT_DOUBLE_EQ(v[0].value_or(0), 6.0 + 4.0 + 0.5) << "до показа, вывод и опрос";
}

TEST(Shoot, ClicksDuringFlashAndOverLimitAreIgnored) {
    Shoot s;
    s.click(kT0);
    s.click(kT0 + ms(50));
    EXPECT_EQ(s.shots().size(), 1U) << "пока горит — та же вспышка";
    for (int i = 1; i < kMaxShots + 3; ++i)
        s.click(kT0 + ms(static_cast<std::uint64_t>(i) * 500));
    EXPECT_EQ(static_cast<int>(s.shots().size()), kMaxShots);
    EXPECT_FALSE(s.visible_ms(0).at(0).has_value()) << "без показа — пусто";
}

TEST(Shoot, CorrectionIsMedianOfVideoMinusVisible) {
    // 240 к/с: кадр — 4,17 мс. Вспышки: видимое 10 мс, кадров 6, 7, 6 и
    // одна без кадров и одна без показа.
    const std::vector<std::optional<double>> visible{10.0, 10.0, 10.0, 10.0, std::nullopt};
    const std::vector<int> frames{6, 7, 6, 0, 9};
    EXPECT_NEAR(camera_correction(visible, frames).value_or(0), 6 * 1000.0 / 240 - 10.0, 1e-9);
    EXPECT_EQ(frames_spread(frames), 3) << "6…9 — введённые";
    EXPECT_FALSE(camera_correction(visible, std::vector<int>{6, 7, 0, 0, 0}))
        << "меньше трёх снимков";
    // Видимое больше снятого — не меньше нуля.
    EXPECT_DOUBLE_EQ(camera_correction(std::vector<std::optional<double>>{50.0, 50.0, 50.0},
                                       std::vector<int>{1, 1, 1})
                         .value_or(-1),
                     0.0);
    EXPECT_EQ(frames_spread(std::vector<int>{0, 0}), 0);
}

}  // namespace
}  // namespace aim::core
