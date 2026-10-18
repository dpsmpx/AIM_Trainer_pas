// 3D-замер «Выглядывание» (D-58): поворот как в CS2, проекция с полем
// зрения 90° при 4:3, луч взгляда и противник за стеной.

#include "core/peek.h"

#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

constexpr Nanoseconds kT0 = ms(1'000);

double degrees(double radians) {
    return radians * 180.0 / std::numbers::pi;
}

// Взгляд на точку p мира.
View look_at(Vec3 p) {
    const Vec3 e = eye();
    const double dx = p.x - e.x;
    const double dy = p.y - e.y;
    const double dz = p.z - e.z;
    return {degrees(std::atan2(dx, dz)), degrees(std::atan2(dy, std::hypot(dx, dz)))};
}

TEST(PeekView, TurnLikeCs2) {
    // 1000 отсчётов при чувствительности 1 — 22°; мышь к себе — взгляд вниз.
    View v = turned({}, 1000, 0, 1.0);
    EXPECT_NEAR(v.yaw, 22.0, 1e-9);
    v = turned(v, 0, 500, 2.0);
    EXPECT_NEAR(v.pitch, -22.0, 1e-9);
    EXPECT_NEAR(turned({}, 0, -100'000, 1.0).pitch, kMaxPitch, 1e-9) << "тангаж — не дальше 89°";
    EXPECT_NEAR(turned({.yaw = 170.0}, 1000, 0, 1.0).yaw, -168.0, 1e-9) << "рыскание — по кругу";
}

TEST(PeekView, DirectionIsViewAxis) {
    for (const View v : {View{}, View{37.0, -12.0}, View{-120.0, 60.0}}) {
        const Vec3 d = direction(v);
        const Vec3 e = eye();
        const Vec3 c = to_view({e.x + d.x, e.y + d.y, e.z + d.z}, v);
        EXPECT_NEAR(c.x, 0.0, 1e-12);
        EXPECT_NEAR(c.y, 0.0, 1e-12);
        EXPECT_NEAR(c.z, 1.0, 1e-12);
        const std::optional<Vec2> s =
            project({e.x + 10 * d.x, e.y + 10 * d.y, e.z + 10 * d.z}, v, {});
        ASSERT_TRUE(s.has_value());
        EXPECT_NEAR(s->x, 400.0, 1e-9) << "что по оси взгляда — под прицелом";
        EXPECT_NEAR(s->y, 300.0, 1e-9);
    }
}

TEST(PeekView, FieldOfView90At4x3AndWiderWindowSeesMore) {
    // 45° вправо — край экрана 800×600; на 16:9 — ближе к середине.
    const Vec3 right45{4.0, kEyeHeight, 4.0};
    const std::optional<Vec2> s = project(right45, {}, {});
    ASSERT_TRUE(s.has_value());
    EXPECT_NEAR(s->x, 800.0, 1e-9);
    const std::optional<Vec2> wide = project(right45, {}, {1600, 900});
    ASSERT_TRUE(wide.has_value());
    EXPECT_LT(wide->x, 1600.0);
    EXPECT_FALSE(project({0.0, kEyeHeight, -3.0}, {}, {})) << "за спиной — не рисуется";
}

TEST(PeekView, RayBox) {
    const Box b{{-1, -1, 4}, {1, 1, 6}};
    EXPECT_NEAR(ray_box({}, {0, 0, 1}, b).value_or(-1), 4.0, 1e-12);
    EXPECT_FALSE(ray_box({}, {0, 0, -1}, b));
    EXPECT_FALSE(ray_box({}, {1, 0, 0}, b));
    EXPECT_NEAR(ray_box({0, 0, 5}, {0, 0, 1}, b).value_or(-1), 0.0, 1e-12) << "изнутри — 0";
}

// Выход справа на глубине 7 м, на самом краю видимого (unit = 0).
Peek right_peek(bool moving = false) {
    ScriptedRandom rng;
    rng.ints({1}).units({0.0, 0.0});
    return Peek::start(kT0, ms(1000), moving, rng);
}

TEST(PeekEnemy, ComesOutStaysAndGoesBack) {
    const Peek p = right_peek();
    EXPECT_EQ(p.side(), 1);
    EXPECT_DOUBLE_EQ(p.z(), kEnemyNearZ);
    const double hidden = p.x_at(kT0);
    const double out = p.x_at(kT0 + ms(900));
    EXPECT_GT(hidden, out);
    EXPECT_GT(out, 0.0);
    EXPECT_FALSE(p.visible(kT0, {}, {})) << "до выхода — за стеной";
    EXPECT_TRUE(p.visible(kT0 + ms(900), {}, {}));
    EXPECT_FALSE(p.visible(kT0 + ms(900), {.yaw = 180.0}, {})) << "за спиной не виден";
    EXPECT_FALSE(p.gone(kT0 + ms(1000)));
    EXPECT_TRUE(p.gone(kT0 + ms(2000)));
    EXPECT_DOUBLE_EQ(p.x_at(kT0 + ms(2000)), hidden);
}

TEST(PeekEnemy, HeadBodyOrWall) {
    const Peek p = right_peek();
    const Nanoseconds t = kT0 + ms(900);
    const Enemy e = p.enemy_at(t);
    const double x = (e.body.min.x + e.body.max.x) / 2;
    EXPECT_EQ(p.hit(t, look_at({x, (e.head.min.y + e.head.max.y) / 2, e.head.min.z})),
              PeekHit::Head);
    EXPECT_EQ(p.hit(t, look_at({x, 0.7, e.body.min.z})), PeekHit::Body);
    EXPECT_EQ(p.hit(t, {.yaw = 20.0}), PeekHit::None) << "стена";
    // До выхода тот же взгляд упирается в стену.
    EXPECT_EQ(p.hit(kT0, look_at({p.x_at(kT0), 1.6, p.z()})), PeekHit::None);
}

TEST(PeekEnemy, WalkingStaysInTheDoorway) {
    const Peek p = right_peek(true);
    const double edge = kGapHalf * p.z() / kWallFar;
    for (Nanoseconds t = kT0 + ms(300); t < kT0 + ms(1200); t += ms(25)) {
        EXPECT_LE(std::abs(p.x_at(t)), edge) << t;
        EXPECT_TRUE(p.visible(t, {}, {})) << t;
    }
}

}  // namespace
}  // namespace aim::core
