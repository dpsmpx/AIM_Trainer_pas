// Цель и её правила из опций замера (D-21, D-37; docs/ARCHITECTURE.md, §2).

#include "core/target.h"

#include <gtest/gtest.h>

#include <cmath>

#include "core/measure.h"
#include "core/rules.h"
#include "core/screen.h"
#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

constexpr Nanoseconds kT0 = ms(10'000);
// Наборы kPresets: 0 — на цвет, затем прежние режимы.
constexpr int kClassic = 1;
constexpr int kTwoButtons = 2;
constexpr int kTracking = 3;
constexpr int kFlick = 4;

// Правила набора при общей жизни цели lifetime_ms.
TargetRules preset_rules(int preset, int lifetime_ms) {
    return target_rules(preset_options(
        preset,
        {.target_size = 40, .lifetime_ms = lifetime_ms, .lives = 15, .ending = Ending::Lives}));
}

// unit() = 0,5 → масштаб 1,0: пик радиуса равен «Размеру круга».
Target classic_at(int x, int y, ScriptedRandom& rng, bool allow_bomb = false) {
    rng.units({0.5}).ints({x, y});
    return Target::spawn(preset_rules(kClassic, 1000), 40, {0, 0}, allow_bomb, kT0, rng);
}

TEST(PresetRules, LifetimeFollowsSettingByD21) {
    for (const int setting : {500, 1000, 2000}) {
        const auto s = static_cast<Nanoseconds>(setting);
        EXPECT_EQ(preset_rules(kClassic, setting).lifetime, ms(s));
        EXPECT_EQ(preset_rules(kTwoButtons, setting).lifetime, ms(s));
        EXPECT_EQ(preset_rules(kFlick, setting).lifetime, ms(s) * 7 / 10);
        EXPECT_EQ(preset_rules(kTracking, setting).lifetime, ms(s) * 5 / 2);
    }
    EXPECT_EQ(preset_rules(kFlick, 1000).lifetime, ms(700));
    EXPECT_EQ(preset_rules(kTracking, 1000).lifetime, ms(2500));
}

TEST(PresetRules, FlagsPerPreset) {
    const TargetRules classic = preset_rules(kClassic, 1000);
    EXPECT_TRUE(classic.grows);
    EXPECT_TRUE(classic.bombs);
    EXPECT_EQ(classic.colors, 1);
    const TargetRules dual = preset_rules(kTwoButtons, 1000);
    EXPECT_EQ(dual.colors, 2);
    EXPECT_EQ(dual.top_reserve, kDualTopReserve);
    const TargetRules tracking = preset_rules(kTracking, 1000);
    EXPECT_FALSE(tracking.grows);
    EXPECT_FALSE(tracking.bombs);
    EXPECT_TRUE(tracking.moves);
    EXPECT_TRUE(tracking.hover);
    const TargetRules flick = preset_rules(kFlick, 1000);
    EXPECT_FALSE(flick.grows);  // D-21: сразу полный размер
    EXPECT_TRUE(flick.bombs);
    EXPECT_EQ(flick.colors, 1);
}

TEST(TargetSpawn, SizeFactorAndPeakRadius) {
    ScriptedRandom rng;
    rng.units({0.0});
    const Target small = Target::spawn(preset_rules(kClassic, 1000), 40, {}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(small.size_factor(), kMinSizeFactor);
    EXPECT_EQ(small.peak_radius(), 26);  // 40 · 0,65
    rng.units({0.75});
    const Target big = Target::spawn(preset_rules(kClassic, 1000), 20, {}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(big.size_factor(), 1.175);
    EXPECT_EQ(big.peak_radius(), 24);  // 23,5 → к чётному
}

TEST(TargetSpawn, PlacementRangesAndReserves) {
    ScriptedRandom rng;
    // Нижние границы: радиус от края, в Dual — ещё 50 px сверху под подсказку.
    rng.units({0.5}).ints({40, 40 + kDualTopReserve, 0});
    const Target dual =
        Target::spawn(preset_rules(kTwoButtons, 1000), 40, {700, 500}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(dual.center().x, 40);
    EXPECT_DOUBLE_EQ(dual.center().y, 40 + kDualTopReserve);
    // Верхние границы: радиус от края и HUD снизу.
    rng.units({0.5}).ints({kWindowWidth - 40, kWindowHeight - 40 - kHudReserve});
    const Target classic = Target::spawn(preset_rules(kClassic, 1000), 40, {0, 0}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(classic.center().x, kWindowWidth - 40);
    EXPECT_DOUBLE_EQ(classic.center().y, kWindowHeight - 40 - kHudReserve);
}

TEST(TargetSpawn, KeepsDistanceFromPreviousTarget) {
    ScriptedRandom rng;
    // Первые две попытки ближе двух радиусов (80 px) к прежней цели.
    rng.units({0.5}).ints({400, 300, 450, 330, 600, 300});
    const Target t = Target::spawn(preset_rules(kClassic, 1000), 40, {400, 300}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(t.center().x, 600);
    EXPECT_DOUBLE_EQ(t.center().y, 300);
}

TEST(TargetSpawn, GivesUpAfterAttemptLimit) {
    ScriptedRandom rng;
    rng.units({0.5});  // ints кончились — всегда нижняя граница, рядом с прежней
    const Target t = Target::spawn(preset_rules(kClassic, 1000), 40, {40, 40}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(t.center().x, 40);
    EXPECT_DOUBLE_EQ(t.center().y, 40);
}

TEST(TargetSpawn, BombOnlyWhenAllowedAndModeHasBombs) {
    ScriptedRandom rng;
    EXPECT_FALSE(classic_at(400, 300, rng.units({}), false).is_bomb());
    rng.units({0.5}).ints({400, 300}).units({0.1});
    EXPECT_TRUE(Target::spawn(preset_rules(kClassic, 1000), 40, {}, true, kT0, rng).is_bomb());
    rng.units({0.5}).ints({400, 300}).units({0.2});
    EXPECT_FALSE(Target::spawn(preset_rules(kClassic, 1000), 40, {}, true, kT0, rng).is_bomb());
    // В Tracking бомб нет: unit() на бомбу не берётся, следующий — направление.
    rng.units({0.5, 0.0}).ints({400, 300, 90});
    const Target tracking = Target::spawn(preset_rules(kTracking, 1000), 40, {}, true, kT0, rng);
    EXPECT_FALSE(tracking.is_bomb());
    EXPECT_DOUBLE_EQ(tracking.velocity().x, 90);
    EXPECT_NEAR(tracking.velocity().y, 0, 1e-9);
}

TEST(TargetSpawn, DualColorAndLifetime) {
    ScriptedRandom rng;
    rng.units({0.5}).ints({400, 300, 1});
    const Target t = Target::spawn(preset_rules(kTwoButtons, 1200), 40, {}, false, kT0, rng);
    EXPECT_EQ(t.color(), 1);
    EXPECT_EQ(t.spawned_at(), kT0);
    EXPECT_EQ(t.expires_at(), kT0 + ms(1200));
}

TEST(TargetRadius, GrowingIsTriangle) {
    ScriptedRandom rng;
    const Target t = classic_at(400, 300, rng);
    EXPECT_DOUBLE_EQ(t.radius_at(kT0), 0);
    EXPECT_DOUBLE_EQ(t.radius_at(kT0 + ms(250)), 20);
    EXPECT_DOUBLE_EQ(t.radius_at(kT0 + ms(500)), 40);
    EXPECT_DOUBLE_EQ(t.radius_at(kT0 + ms(750)), 20);
    EXPECT_DOUBLE_EQ(t.radius_at(kT0 + ms(1000)), 0);
    EXPECT_FALSE(t.alive_at(kT0 + ms(1000)));
    EXPECT_DOUBLE_EQ(t.radius_at(kT0 - 1), 0);
}

TEST(TargetRadius, DrawnRadiusIsWholePixels) {
    // На экране — целые пиксели, половина — к чётному, как рисует программа:
    // растущая цель в первые миллисекунды не нарисована.
    ScriptedRandom rng;
    const Target t = classic_at(400, 300, rng);
    EXPECT_EQ(t.drawn_radius(kT0 + ms(5)), 0) << "0,4 px";
    EXPECT_EQ(t.drawn_radius(kT0 + ms(6) + 250'000), 0) << "0,5 px — к чётному";
    EXPECT_EQ(t.drawn_radius(kT0 + ms(7)), 1) << "0,56 px";
    EXPECT_EQ(t.drawn_radius(kT0 + ms(500)), 40);
    EXPECT_EQ(t.drawn_radius(kT0 + ms(995)), 0);
}

TEST(TargetRadius, FlickAndTrackingAreFullSizeAtOnce) {
    ScriptedRandom rng;
    rng.units({0.5}).ints({400, 300});
    const Target flick = Target::spawn(preset_rules(kFlick, 1000), 40, {}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(flick.radius_at(kT0), 40);
    EXPECT_DOUBLE_EQ(flick.radius_at(kT0 + ms(699)), 40);
    EXPECT_DOUBLE_EQ(flick.radius_at(kT0 + ms(700)), 0);
    rng.units({0.5, 0.25}).ints({400, 300, 60});
    const Target tracking = Target::spawn(preset_rules(kTracking, 1000), 40, {}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(tracking.radius_at(kT0 + ms(2499)), 40);
}

TEST(TargetHit, OnlyAfterShownAndWhileAlive) {
    ScriptedRandom rng;
    Target t = classic_at(400, 300, rng);
    EXPECT_FALSE(t.hit({400, 300}, MouseButton::Left, kT0 + ms(500)).hit) << "ещё не показана";
    t.mark_shown(kT0, kT0 + ms(5));  // в кадре на момент появления радиус 0
    EXPECT_FALSE(t.shown_at());
    // Радиус 0,48 px: на экране цели нет — и реакция не отсюда (D-12).
    t.mark_shown(kT0 + ms(6), kT0 + ms(8));
    EXPECT_FALSE(t.shown_at());
    t.mark_shown(kT0 + ms(16), kT0 + ms(20));
    ASSERT_TRUE(t.shown_at());
    EXPECT_EQ(t.shown_at().value_or(0), kT0 + ms(20));
    EXPECT_FALSE(t.hit({400, 300}, MouseButton::Left, kT0 + ms(19)).hit) << "щелчок до показа";
    EXPECT_TRUE(t.hit({400, 300}, MouseButton::Left, kT0 + ms(500)).hit);
    EXPECT_FALSE(t.hit({400, 300}, MouseButton::Left, kT0 + ms(1000)).hit) << "жизнь кончилась";
    t.mark_shown(kT0 + ms(600), kT0 + ms(610));
    EXPECT_EQ(t.shown_at().value_or(0), kT0 + ms(20)) << "первый показ не переписывается";
}

TEST(TargetHit, RadiusAtClickTimeAndAccuracy) {
    ScriptedRandom rng;
    Target t = classic_at(400, 300, rng);
    t.mark_shown(kT0 + ms(16), kT0 + ms(16));
    const HitInfo center = t.hit({400, 300}, MouseButton::Left, kT0 + ms(500));
    EXPECT_TRUE(center.hit);
    EXPECT_DOUBLE_EQ(center.accuracy, 1.0);
    const HitInfo half = t.hit({420, 300}, MouseButton::Left, kT0 + ms(500));
    EXPECT_DOUBLE_EQ(half.accuracy, 0.5);
    EXPECT_TRUE(t.hit({440, 300}, MouseButton::Left, kT0 + ms(500)).hit) << "край — попадание";
    EXPECT_FALSE(t.hit({441, 300}, MouseButton::Left, kT0 + ms(500)).hit);
    // В момент 250 мс радиус 20: та же точка 30 px — мимо.
    EXPECT_FALSE(t.hit({430, 300}, MouseButton::Left, kT0 + ms(250)).hit);
}

TEST(TargetHit, ButtonsByMode) {
    ScriptedRandom rng;
    Target classic = classic_at(400, 300, rng);
    classic.mark_shown(kT0 + ms(16), kT0 + ms(16));
    EXPECT_FALSE(classic.hit({400, 300}, MouseButton::Right, kT0 + ms(500)).hit);

    rng.units({0.5}).ints({400, 300, 1});
    Target red = Target::spawn(preset_rules(kTwoButtons, 1000), 40, {}, false, kT0, rng);
    red.mark_shown(kT0 + ms(16), kT0 + ms(16));
    EXPECT_FALSE(red.hit({400, 300}, MouseButton::Left, kT0 + ms(500)).hit);
    EXPECT_TRUE(red.hit({400, 300}, MouseButton::Right, kT0 + ms(500)).hit);

    rng.units({0.5}).ints({400, 300, 0});
    Target blue = Target::spawn(preset_rules(kTwoButtons, 1000), 40, {}, false, kT0, rng);
    blue.mark_shown(kT0 + ms(16), kT0 + ms(16));
    EXPECT_TRUE(blue.hit({400, 300}, MouseButton::Left, kT0 + ms(500)).hit);
    EXPECT_FALSE(blue.hit({400, 300}, MouseButton::Right, kT0 + ms(500)).hit);
}

TEST(TargetHit, FourColorsEachByOwnButton) {
    // Четыре кнопки (D-55): цвет — between(0, 3), берётся только своей
    // кнопкой.
    const TargetRules rules = target_rules({.buttons = Buttons::Four});
    const std::array<MouseButton, 4> buttons{MouseButton::Left, MouseButton::Right, MouseButton::X1,
                                             MouseButton::X2};
    for (int color = 0; color < 4; ++color) {
        ScriptedRandom rng;
        rng.units({0.5}).ints({400, 300, color});
        Target t = Target::spawn(rules, 40, {}, false, kT0, rng);
        ASSERT_EQ(t.color(), color);
        t.mark_shown(kT0 + ms(16), kT0 + ms(16));
        for (int b = 0; b < 4; ++b)
            EXPECT_EQ(t.hit({400, 300}, buttons.at(static_cast<std::size_t>(b)), kT0 + ms(500)).hit,
                      b == color)
                << "цвет " << color << ", кнопка " << b;
        EXPECT_EQ(button_of_color(color), buttons.at(static_cast<std::size_t>(color)));
    }
}

TEST(TargetHit, BombAnyButton) {
    ScriptedRandom rng;
    rng.units({0.5}).ints({400, 300}).units({0.0});
    Target bomb = Target::spawn(preset_rules(kClassic, 1000), 40, {}, true, kT0, rng);
    ASSERT_TRUE(bomb.is_bomb());
    bomb.mark_shown(kT0 + ms(16), kT0 + ms(16));
    for (const MouseButton b : {MouseButton::Left, MouseButton::Right}) {
        const HitInfo info = bomb.hit({405, 300}, b, kT0 + ms(500));
        EXPECT_TRUE(info.hit);
        EXPECT_TRUE(info.bomb);
    }
}

TEST(TargetPoints, ThirteenOverSizeTimesCombo) {
    ScriptedRandom rng;
    rng.units({0.0}).ints({400, 300});
    const Target smallest = Target::spawn(preset_rules(kClassic, 1000), 40, {}, false, kT0, rng);
    EXPECT_EQ(smallest.points(1.0), 20);  // 13 / 0,65
    EXPECT_EQ(smallest.points(1.5), 30);
    EXPECT_EQ(smallest.points(2.0), 40);
    const Target unit = classic_at(400, 300, rng);
    EXPECT_EQ(unit.points(1.0), 13);
    EXPECT_EQ(unit.points(1.5), 20);  // 19,5 → к чётному
}

Target tracking_at(int x, int y, double angle_unit, int speed, ScriptedRandom& rng) {
    rng.units({0.5, angle_unit}).ints({x, y, speed});
    return Target::spawn(preset_rules(kTracking, 1000), 40, {0, 0}, false, kT0, rng);
}

TEST(TargetMove, MovesAtSpeedInAnyDirection) {
    ScriptedRandom rng;
    Target t = tracking_at(400, 300, 0.125, 100, rng);  // 45°
    t.move(ms(1000));
    EXPECT_NEAR(t.center().x, 400 + 100 / std::sqrt(2.0), 1e-9);
    EXPECT_NEAR(t.center().y, 300 + 100 / std::sqrt(2.0), 1e-9);
    // Малые шаги складываются: 250 шагов по 4 мс — то же, что 1 с (AUD-04).
    Target u = tracking_at(400, 300, 0.125, 100, rng);
    for (int i = 0; i < 250; ++i)
        u.move(ms(4));
    EXPECT_NEAR(u.center().x, t.center().x, 1e-6);
    EXPECT_NEAR(u.center().y, t.center().y, 1e-6);
}

TEST(TargetMove, BouncesByOwnRadiusAboveHud) {
    ScriptedRandom rng;
    Target down = tracking_at(400, 470, 0.25, 100, rng);  // вниз, к HUD
    down.move(ms(1000));
    const double bottom = kWindowHeight - 40 - kHudReserve;
    EXPECT_DOUBLE_EQ(down.center().y, bottom);
    EXPECT_LT(down.velocity().y, 0);
    Target left = tracking_at(60, 300, 0.5, 100, rng);  // влево, к краю
    left.move(ms(1000));
    EXPECT_DOUBLE_EQ(left.center().x, 40);
    EXPECT_GT(left.velocity().x, 0);
    // Долгое движение не выводит цель за край и под HUD.
    Target wander = tracking_at(400, 300, 0.1, 119, rng);
    for (int i = 0; i < 5000; ++i) {
        wander.move(ms(7));
        ASSERT_GE(wander.center().x, 40);
        ASSERT_LE(wander.center().x, kWindowWidth - 40);
        ASSERT_GE(wander.center().y, 40);
        ASSERT_LE(wander.center().y, bottom);
    }
}

TEST(TargetMove, BouncesBelowButtonsHint) {
    // Кнопки «по цвету» с движением: цель не заходит под подсказку кнопок
    // сверху — ни при появлении, ни при отскоке.
    TargetRules rules = preset_rules(kTracking, 1000);
    rules.top_reserve = kDualTopReserve;
    ScriptedRandom rng;
    rng.units({0.5, 0.75}).ints({400, 100, 119});  // вверх
    Target t = Target::spawn(rules, 40, {0, 0}, false, kT0, rng);
    t.move(ms(1000));
    EXPECT_DOUBLE_EQ(t.center().y, 40 + kDualTopReserve);
    EXPECT_GT(t.velocity().y, 0);
}

TEST(TargetField, SpawnAndBounceUseTheField) {
    // Поле во весь экран (D-52): цели — по всему полю, отскок — от его краёв.
    constexpr Field kBig{.w = 1600, .h = 900};
    TargetRules rules = preset_rules(kClassic, 1000);
    rules.field = kBig;
    ScriptedRandom rng;
    rng.units({0.5}).ints({kBig.w - 40, kBig.h - 40 - kHudReserve});
    const Target far = Target::spawn(rules, 40, {0, 0}, false, kT0, rng);
    EXPECT_DOUBLE_EQ(far.center().x, kBig.w - 40);
    EXPECT_DOUBLE_EQ(far.center().y, kBig.h - 40 - kHudReserve);

    TargetRules moving = preset_rules(kTracking, 1000);
    moving.field = kBig;
    rng.units({0.5, 0.0}).ints({1500, 450, 119});  // вправо
    Target t = Target::spawn(moving, 40, {0, 0}, false, kT0, rng);
    t.move(ms(1000));
    EXPECT_DOUBLE_EQ(t.center().x, kBig.w - 40) << "край поля, а не окна 800";
    EXPECT_LT(t.velocity().x, 0);
    for (int i = 0; i < 5000; ++i) {
        t.move(ms(7));
        ASSERT_GE(t.center().x, 40);
        ASSERT_LE(t.center().x, kBig.w - 40);
        ASSERT_LE(t.center().y, kBig.h - 40 - kHudReserve);
    }
}

TEST(TargetHover, CompletesAfterHoldAndDecaysTwiceAsFast) {
    ScriptedRandom rng;
    Target t = tracking_at(400, 300, 0.0, 60, rng);
    const Nanoseconds now = kT0 + ms(100);
    EXPECT_FALSE(t.hover({400, 300}, ms(500), now));
    EXPECT_EQ(t.hover_progress(), ms(500));
    EXPECT_FALSE(t.hover({0, 0}, ms(100), now));
    EXPECT_EQ(t.hover_progress(), ms(300));
    EXPECT_FALSE(t.hover({0, 0}, ms(1000), now));
    EXPECT_EQ(t.hover_progress(), 0U);
    EXPECT_FALSE(t.hover({420, 300}, ms(899), now));
    EXPECT_TRUE(t.hover({420, 300}, ms(1), now));
}

TEST(TargetHover, HoldIsShareOfLifeNotLongerThan900) {
    // D-63: удержание — 60 % жизни цели, не дольше 900 мс.
    ScriptedRandom rng;
    EXPECT_EQ(tracking_at(400, 300, 0.0, 60, rng).hold(), kTrackingHold) << "жизнь 2,5 с";
    TargetRules rules = preset_rules(kTracking, 1000);
    rules.lifetime = ms(800);
    rng.units({0.5, 0.0}).ints({400, 300, 60});
    Target short_life = Target::spawn(rules, 40, {0, 0}, false, kT0, rng);
    EXPECT_EQ(short_life.hold(), ms(480));
    EXPECT_FALSE(short_life.hover({400, 300}, ms(479), kT0 + ms(479)));
    EXPECT_TRUE(short_life.hover({400, 300}, ms(1), kT0 + ms(480)))
        << "цель жизнью 800 мс берётся наведением";
}

TEST(TargetHover, GrowingTargetCountsByItsRadiusNow) {
    // Наведение с ростом («Свой набор»): на цели — в её радиусе сейчас, как
    // CurrentRadius образца, а не в пике.
    ScriptedRandom rng;
    Target t = classic_at(400, 300, rng);
    EXPECT_FALSE(t.hover({410, 300}, ms(16), kT0 + ms(50))) << "радиус 4 px, курсор — в 10";
    EXPECT_EQ(t.hover_progress(), 0U);
    EXPECT_FALSE(t.hover({410, 300}, ms(16), kT0 + ms(500))) << "радиус 40 px";
    EXPECT_EQ(t.hover_progress(), ms(16));
}

}  // namespace
}  // namespace aim::core
