// 3D-замер (D-58, D-60, D-61): поворот как в CS2, проекция с полем зрения
// 90° при 4:3, луч взгляда, противник за стеной и за ящиком, ходьба.

#include "core/peek.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

constexpr Nanoseconds kT0 = ms(1'000);

View look_at(Vec3 p) {
    return view_at(p);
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
        const Vec2 at = s.value_or(Vec2{});
        EXPECT_NEAR(at.x, 400.0, 1e-9) << "что по оси взгляда — под прицелом";
        EXPECT_NEAR(at.y, 300.0, 1e-9);
    }
}

TEST(PeekView, FieldOfView90At4x3AndWiderWindowSeesMore) {
    // 45° вправо — край экрана 800×600; на 16:9 — ближе к середине.
    const Vec3 right45{4.0, kEyeHeight, 4.0};
    const std::optional<Vec2> s = project(right45, {}, {});
    ASSERT_TRUE(s.has_value());
    EXPECT_NEAR(s.value_or(Vec2{}).x, 800.0, 1e-9);
    const std::optional<Vec2> wide = project(right45, {}, {1600, 900});
    ASSERT_TRUE(wide.has_value());
    EXPECT_LT(wide.value_or(Vec2{1600, 0}).x, 1600.0);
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
    return Peek::start(Arena::Doorway, Range::Any, kT0, ms(1000), moving, rng);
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

TEST(PeekEnemy, SeenByItsSideFaceFirst) {
    // Из-за правого края прохода первой выходит левая боковая грань, её
    // дальнее ребро; показ — уже по нему (D-12), когда передняя грань ещё за
    // стеной.
    const Peek p = right_peek();
    Nanoseconds first = 0;
    for (Nanoseconds t = kT0; t < kT0 + ms(1000) && first == 0; t += ms(1))
        if (p.visible(t, view_at(head_center(p.enemy_at(t))), {})) first = t;
    ASSERT_GT(first, kT0);
    const Box body = p.enemy_at(first).body;
    const double edge_front = kGapHalf * body.min.z / kWallFar;
    EXPECT_GT(body.min.x + 0.02, edge_front) << "передняя грань ещё за стеной";
    EXPECT_FALSE(p.visible(first - ms(1), view_at(head_center(p.enemy_at(first))), {}));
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

// Выход из-за ящика crate площадки, справа или слева, на шаге out от края.
Peek yard_peek(int crate, int side, double out, bool moving = false) {
    ScriptedRandom rng;
    rng.ints({side > 0 ? 1 : 0, crate}).units({out});
    return Peek::start(Arena::Yard, Range::Any, kT0, ms(1000), moving, rng);
}

TEST(PeekEnemy, YardEnemyBehindItsCrateInItsRange) {
    // Близко — 5–15 м, средне — 15–30, далеко — 30–50 (D-61).
    struct Band {
        Range range;
        double from;
        double to;
    };
    for (const Band b : {Band{Range::Near, 5, 15}, Band{Range::Mid, 15, 30},
                         Band{Range::Far, 30, 50}, Band{Range::Any, 5, 50}}) {
        const CrateSpan span = crates_of(b.range);
        ASSERT_LT(span.first, span.end);
        for (int c = span.first; c < span.end; ++c) {
            ScriptedRandom rng;
            rng.ints({1, c});
            const Peek p = Peek::start(Arena::Yard, b.range, kT0, ms(1000), false, rng);
            EXPECT_GE(p.z(), b.from) << c;
            EXPECT_LE(p.z(), b.to) << c;
        }
    }
}

TEST(PeekEnemy, YardHasFairPeeksFromStartInEveryRange) {
    // Из начала замера у каждого ящика хоть одна сторона — честная: за
    // ящиком противник скрыт, выйдя — виден (D-61); стоящий виден, пока на
    // виду (ходящий может зайти за другой ящик), ящиков никто не задевает.
    const Scene& yard = scene_of(Arena::Yard);
    for (int c = 0; c < static_cast<int>(kCrates.size()); ++c) {
        int fair = 0;
        for (const int side : {-1, 1})
            for (const double out : {0.0, 1.0})
                for (const bool moving : {false, true}) {
                    const Peek p = yard_peek(c, side, out, moving);
                    EXPECT_EQ(p.side(), side);
                    for (Nanoseconds t = kT0; t < kT0 + ms(3000); t += ms(50)) {
                        const Enemy e = p.enemy_at(t);
                        const auto apart = [&](const Box& b) {
                            return e.body.max.x <= b.min.x || e.body.min.x >= b.max.x ||
                                   e.body.max.z <= b.min.z || e.body.min.z >= b.max.z;
                        };
                        for (const Box& b : yard.obstacles)
                            EXPECT_TRUE(apart(b)) << "ящик " << c << " задевает";
                        for (const Box& b : yard.bounds)
                            EXPECT_TRUE(apart(b)) << "ящик " << c << ": в краевой стене";
                    }
                    if (!p.fair_from({})) continue;
                    ++fair;
                    if (moving) continue;
                    for (Nanoseconds t = kT0 + ms(600); t < kT0 + ms(1300); t += ms(100))
                        EXPECT_TRUE(p.visible(t, view_at(head_center(p.enemy_at(t))), {}))
                            << "ящик " << c << " сторона " << side << " t " << t;
                }
        EXPECT_GE(fair, 4) << "ящик " << c;
    }
}

TEST(PeekEnemy, DoorwayPeeksAreFairFromStart) {
    // У прохода из начала замера честен любой выход: прежние реплеи (D-58)
    // повторяются без перебора.
    for (const int side : {0, 1})
        for (const double depth : {0.0, 0.5, 1.0})
            for (const double out : {0.0, 1.0})
                for (const bool moving : {false, true}) {
                    ScriptedRandom rng;
                    rng.ints({side}).units({depth, out});
                    const Peek p =
                        Peek::start(Arena::Doorway, Range::Any, kT0, ms(1000), moving, rng);
                    EXPECT_TRUE(p.fair_from({})) << side << " " << depth << " " << out;
                }
}

// Два прохода (D-66): выход у края side (0 — левый, 1 — правый) прохода
// door (0 — левого, 1 — правого).
Peek doors_peek(int door, int side, double depth, double out, bool moving = false, Spot from = {}) {
    ScriptedRandom rng;
    rng.ints({side, door}).units({depth, out});
    return Peek::start(Arena::Doors, Range::Any, kT0, ms(1000), moving, rng, from);
}

TEST(PeekEnemy, DoorsExitFromEveryEdgeOfBothDoorways) {
    // Четыре места выхода: края левого и правого прохода; из начала замера
    // каждый выход честен — за стеной, потом голова на виду; на виду — в
    // своём проходе, ходит — тоже в нём.
    for (const int door : {0, 1})
        for (const int side : {0, 1})
            for (const double depth : {0.0, 0.5, 1.0})
                for (const double out : {0.0, 1.0})
                    for (const bool moving : {false, true}) {
                        const Peek p = doors_peek(door, side, depth, out, moving);
                        const int sign = door == 0 ? -1 : 1;
                        EXPECT_EQ(p.door(), sign);
                        EXPECT_EQ(p.side(), side == 0 ? -1 : 1);
                        EXPECT_TRUE(p.fair_from({})) << door << side << depth << out;
                        EXPECT_FALSE(p.in_sight(kT0, {})) << "до выхода — за стеной";
                        for (Nanoseconds t = kT0 + ms(500); t < kT0 + ms(1200); t += ms(50)) {
                            const double x = p.x_at(t);
                            EXPECT_TRUE(p.in_sight(t, {})) << door << side << " " << t;
                            EXPECT_GT(sign * x, kDoorsOffset - kGapHalf) << "в своём проходе";
                        }
                    }
    // Из правого прохода не видно в левый: у одной глубины — не мешают.
    EXPECT_FALSE(doors_peek(0, 1, 0.0, 0.0).overlaps(doors_peek(1, 0, 0.0, 0.0)));
    EXPECT_TRUE(doors_peek(1, 0, 0.0, 0.0).overlaps(doors_peek(1, 1, 0.0, 0.0)));
}

TEST(PeekEnemy, DoorsFairFromInFrontOfTheWall) {
    // Сбоку перед стеной хоть один выход честен; дальний проход под острым
    // углом сквозь стену в метр не виден — его выход не честен, Game
    // возьмёт другой.
    for (const Spot at : {Spot{-4.0, 1.0}, Spot{3.0, 3.0}, Spot{0.5, -3.0}}) {
        int fair = 0;
        for (const int door : {0, 1})
            for (const int side : {0, 1})
                fair += doors_peek(door, side, 0.5, 0.5, false, at).fair_from(at) ? 1 : 0;
        EXPECT_GE(fair, 2) << at.x << " " << at.z;
    }
    EXPECT_FALSE(doors_peek(0, 1, 0.0, 0.5, false, {3.0, 3.0}).fair_from({3.0, 3.0}));
}

TEST(PeekEnemy, ExitCornerIsOnTheSideOfTheExit) {
    // Префайр (D-67): метка — у края укрытия со стороны выхода.
    EXPECT_EQ(right_peek().exit_corner(), (Vec3{kGapHalf, kBodyHeight, kWallNear}));
    EXPECT_EQ(doors_peek(1, 0, 0.5, 0.5).exit_corner(),
              (Vec3{kDoorsOffset - kGapHalf, kBodyHeight, kWallNear}));
    const Crate& c = kCrates.at(3);
    EXPECT_EQ(yard_peek(3, -1, 0.0).exit_corner(),
              (Vec3{c.x - kCrateHalfWidth, kBodyHeight, c.z - kCrateHalfDepth}));
    // Угол от взгляда: прямо — 0°, вбок — 90°.
    const Vec3 ahead{0.0, kEyeHeight, 5.0};
    EXPECT_NEAR(angle_to(look_at(ahead), ahead), 0.0, 1e-9);
    EXPECT_NEAR(angle_to({.yaw = 90.0}, ahead), 90.0, 1e-9);
}

// ---- Круг (D-103) ----

// Направление на точку (x, z) с места from, градусы: 0 — вперёд, 90 —
// вправо.
double bearing(double x, double z, Spot from = {}) {
    return std::atan2(x - from.x, z - from.z) * 180.0 / std::numbers::pi;
}

// Сколько градусов от взгляда yaw до направления b.
double off_view(double b, double yaw) {
    return std::abs(std::remainder(b - yaw, 360.0));
}

// Выход из-за ящика crate круга из середины, справа или слева, на шаге out
// от края: взгляд — от ящика (yaw = его направление + 180°), выбор — ящики
// crate − 2 … crate + 2, номер crate среди них — по порядку kRingCrates.
Peek ring_peek(int crate, int side, double out, bool moving = false) {
    int k = 0;
    for (int d = -2; d <= 2; ++d)
        if ((crate + d + 8) % 8 < crate) ++k;
    const Crate& c = kRingCrates.at(static_cast<std::size_t>(crate));
    ScriptedRandom rng;
    rng.ints({side > 0 ? 1 : 0, k}).units({out});
    return Peek::start(Arena::Ring, Range::Any, kT0, ms(1000), moving, rng, {},
                       bearing(c.x, c.z) + 180.0);
}

TEST(PeekRing, ExitIsOutOfViewAtTheStartOfThePause) {
    // Ящик выхода — в 60° от взгляда и дальше; вышел — на экране 4:3 его
    // нет, но сцена его не закрывает: развернись — увидишь.
    for (const double yaw : {0.0, 22.5, 90.0, -135.0, 180.0, 61.0})
        for (int k = 0; k < 5; ++k)
            for (const int side : {0, 1}) {
                ScriptedRandom rng;
                rng.ints({side, k}).units({0.5});
                const Peek p =
                    Peek::start(Arena::Ring, Range::Any, kT0, ms(1000), false, rng, {}, yaw);
                EXPECT_GE(off_view(bearing(p.x_at(kT0), p.z_at(kT0)), yaw), kFlankMinAngle - 1e-9)
                    << yaw << " " << k;
                ASSERT_TRUE(p.fair_from({})) << yaw << " " << k << " " << side;
                const Nanoseconds out = kT0 + ms(800);
                EXPECT_TRUE(p.in_sight(out, {})) << yaw << " " << k << " " << side;
                EXPECT_FALSE(p.visible(out, {.yaw = yaw}, {})) << yaw << " " << k << " " << side;
                EXPECT_TRUE(p.visible(out, view_at(head_center(p.enemy_at(out))), {}));
            }
}

TEST(PeekRing, EveryBoxHidesAndShowsFromTheMiddle) {
    // У каждого ящика из середины круга честны обе стороны: за ящиком
    // противник скрыт, вышел — виден; ни ящиков, ни краёв он не задевает.
    const Scene& ring = scene_of(Arena::Ring);
    for (int c = 0; c < static_cast<int>(kRingCrates.size()); ++c)
        for (const int side : {-1, 1})
            for (const double out : {0.0, 1.0})
                for (const bool moving : {false, true}) {
                    const Peek p = ring_peek(c, side, out, moving);
                    EXPECT_EQ(p.side(), side);
                    for (Nanoseconds t = kT0; t < kT0 + ms(3000); t += ms(50)) {
                        const Enemy e = p.enemy_at(t);
                        const auto apart = [&](const Box& b) {
                            return e.body.max.x <= b.min.x || e.body.min.x >= b.max.x ||
                                   e.body.max.z <= b.min.z || e.body.min.z >= b.max.z;
                        };
                        for (const Box& b : ring.obstacles)
                            EXPECT_TRUE(apart(b)) << "ящик " << c << " задевает";
                        for (const Box& b : ring.bounds)
                            EXPECT_TRUE(apart(b)) << "ящик " << c << ": в краевой стене";
                    }
                    EXPECT_TRUE(p.fair_from({})) << "ящик " << c << " сторона " << side;
                    const Crate& box = kRingCrates.at(static_cast<std::size_t>(c));
                    EXPECT_GT(std::hypot(p.x_at(kT0), p.z_at(kT0)), std::hypot(box.x, box.z))
                        << "за ящиком от середины";
                }
}

TEST(PeekRing, ExitCornerAndPlaceInTheWorld) {
    // Ящик справа (10, 0): «вправо» от луча из середины — к −z; угол выхода
    // — ближний к середине. Ящик по диагонали — ромб: угол выхода — один.
    const Peek east = ring_peek(2, 1, 0.0);
    EXPECT_EQ(east.exit_corner(), (Vec3{10.0 - kPillarHalf, kBodyHeight, -kPillarHalf}));
    const Nanoseconds out = kT0 + ms(800);
    EXPECT_NEAR(east.z_at(kT0), 0.0, 1e-9) << "в тени из середины";
    EXPECT_GT(east.x_at(kT0), 10.0 + kPillarHalf);
    EXPECT_LT(east.z_at(out), -kPillarHalf - kBodyHalfWidth) << "вышел вправо от луча";
    EXPECT_NEAR(east.x_at(out), east.x_at(kT0), 1e-9) << "поперёк луча";
    const Crate& d = kRingCrates.at(1);
    EXPECT_EQ(ring_peek(1, -1, 0.0).exit_corner(),
              (Vec3{d.x - kPillarHalf, kBodyHeight, d.z + kPillarHalf}));
}

TEST(PeekRing, FairFromAsideAndNotFromNextToTheBox) {
    // С места игрока в стороне от середины выход прячется в тени ящика с
    // этого места; вплотную к ящику — нечестен.
    const Spot aside{3.0, -2.0};
    int fair = 0;
    for (int k = 0; k < 5; ++k)
        for (const int side : {0, 1}) {
            ScriptedRandom rng;
            rng.ints({side, k}).units({0.5});
            if (Peek::start(Arena::Ring, Range::Any, kT0, ms(1000), false, rng, aside, 0.0)
                    .fair_from(aside))
                ++fair;
        }
    EXPECT_GE(fair, 8);
    const Peek p = ring_peek(0, 1, 0.5);
    EXPECT_FALSE(p.fair_from({p.x_at(kT0) + 0.2, p.z_at(kT0) - 0.6})) << "за ящиком, рядом";
}

// ---- Здание (D-103) ----

// Выход из окна window (−1, 0, 1) этажа level здания, справа или слева, на
// середине глубины комнаты, на шаге out от края.
Peek facade_peek(int level, int window, int side, double out = 0.5) {
    ScriptedRandom rng;
    rng.ints({side > 0 ? 1 : 0, level, window + 1}).units({0.5, out});
    return Peek::start(Arena::Facade, Range::Any, kT0, ms(1000), false, rng);
}

TEST(PeekFacade, EnemyStandsOnItsFloorAndComesOutInItsWindow) {
    for (int level = 0; level < kFloors; ++level)
        for (const int window : {-1, 0, 1})
            for (const int side : {-1, 1}) {
                const Peek p = facade_peek(level, window, side);
                const double ground = level * kFloorHeight;
                EXPECT_DOUBLE_EQ(p.ground(), ground);
                EXPECT_EQ(p.door(), window);
                const Nanoseconds t = p.out_at() + ms(100);
                const Enemy e = p.enemy_at(t);
                EXPECT_DOUBLE_EQ(e.body.min.y, ground) << "на полу своего этажа";
                EXPECT_DOUBLE_EQ(e.head.max.y, ground + kHeadTop);
                EXPECT_GT(e.body.min.z, kFacadeFar) << "в комнате за фасадом";
                EXPECT_LT(e.body.max.z, kFacadeBack);
                // За простенком скрыт, вышел — в окне на виду (лучи из
                // начала замера расходятся: полоса в комнате шире окна).
                EXPECT_FALSE(p.in_sight(kT0, {})) << "за простенком";
                EXPECT_TRUE(p.in_sight(t, {})) << "в окне";
                const double center = window * kWindowSpacing;
                EXPECT_EQ(p.exit_corner(),
                          (Vec3{center + side * kWindowHalf, ground + kBodyHeight, kFacadeNear}));
            }
}

TEST(PeekFacade, EveryWindowHasAFairExitFromTheStart) {
    // Из начала замера у каждого окна каждого этажа честна хоть одна
    // сторона: за простенком скрыт, вышел — голова на виду.
    for (int level = 0; level < kFloors; ++level)
        for (const int window : {-1, 0, 1}) {
            int fair = 0;
            for (const int side : {-1, 1}) {
                const Peek p = facade_peek(level, window, side);
                if (!p.fair_from({})) continue;
                ++fair;
                const Nanoseconds t = p.out_at() + ms(300);
                EXPECT_TRUE(p.visible(t, view_at(head_center(p.enemy_at(t))), {}));
            }
            EXPECT_GE(fair, 1) << "этаж " << level << " окно " << window;
        }
}

TEST(PeekFacade, SillHidesTheLegsHeadIsHit) {
    // Верхний этаж: голова — попадание; ноги — за подоконником, луч ловит
    // фасад.
    const Peek p = facade_peek(2, 0, 1);
    ASSERT_TRUE(p.fair_from({}));
    const Nanoseconds t = p.out_at() + ms(300);
    const Enemy e = p.enemy_at(t);
    EXPECT_EQ(p.hit(t, view_at(head_center(e))), PeekHit::Head);
    const Vec3 feet{(e.body.min.x + e.body.max.x) / 2, e.body.min.y + 0.2, e.body.min.z};
    EXPECT_EQ(p.hit(t, view_at(feet)), PeekHit::None);
    EXPECT_GT(view_at(head_center(e)).pitch, 20.0) << "вверх";
}

TEST(PeekFacade, WalkingStopsAtTheFacade) {
    Spot at;
    for (int i = 0; i < 100; ++i)
        at = walked(at, kWalkForward, 0.0, ms(50), scene_of(Arena::Facade));
    EXPECT_LE(at.z, kFacadeNear - kPlayerRadius + 1e-9);
    EXPECT_GT(at.z, kFacadeNear - kPlayerRadius - 0.1);
}

// ---- Стрейф (D-103) ----

// Стрейф из-за ящика crate площадки, справа или слева; turn — доля
// разворотов между kStrafeMinTurn и kStrafeMaxTurn (все одинаковые).
Peek strafe_peek(int crate, int side, Strafe speed, double turn, Nanoseconds exposure = ms(3000)) {
    ScriptedRandom rng;
    rng.ints({side > 0 ? 1 : 0, crate}).units({0.0});
    for (int i = 0; i < 20; ++i)
        rng.units({turn});
    return Peek::strafe(Range::Any, speed, kT0, exposure, rng);
}

TEST(PeekStrafe, RunsInItsBandAtItsSpeedAndTurnsOnTime) {
    // Шагом, развороты через 1 с: полоса 3 м проходится за 1,2 с — край не
    // достигается; сначала — от ящика, дальше — туда и обратно.
    for (const int side : {-1, 1}) {
        const Peek p = strafe_peek(3, side, Strafe::Walk, 1.0);
        const Nanoseconds out = p.out_at();
        ASSERT_EQ(p.back_at(), out + ms(3000));
        const double start = p.x_at(out);
        EXPECT_NEAR(p.x_at(out + ms(400)), start + side * kStrafeWalkSpeed * 0.4, 1e-6);
        EXPECT_EQ(p.turns(), (std::vector<Nanoseconds>{out + ms(1000), out + ms(2000)}));
        EXPECT_NEAR(p.x_at(out + ms(1000)), start + side * kStrafeWalkSpeed, 1e-6);
        EXPECT_NEAR(p.x_at(out + ms(2000)), start, 1e-6) << "обратно — к месту выхода";
        for (Nanoseconds t = out; t <= p.back_at(); t += ms(20)) {
            const double along = (p.x_at(t) - start) * side;
            EXPECT_GE(along, -1e-6);
            EXPECT_LE(along, kStrafeSpan + 1e-6);
            EXPECT_DOUBLE_EQ(p.z_at(t), p.z());
        }
        EXPECT_FALSE(p.gone(p.back_at())) << "затем прячется";
        EXPECT_TRUE(p.gone(p.back_at() + ms(3000)));
    }
}

TEST(PeekStrafe, TurnsAtTheEdgeOfItsBand) {
    // Бегом, развороты через 1 с: до края 3 м — 0,6 с, там — разворот сам,
    // затем — по времени.
    const Peek p = strafe_peek(3, 1, Strafe::Run, 1.0);
    const Nanoseconds out = p.out_at();
    const std::vector<Nanoseconds> turns = p.turns();
    ASSERT_GE(turns.size(), 2U);
    EXPECT_EQ(turns[0], out + ms(600)) << "край полосы";
    EXPECT_EQ(turns[1], out + ms(1000)) << "по времени";
    EXPECT_NEAR(p.x_at(turns[0]) - p.x_at(out), kStrafeSpan, 1e-6);
    // Развороты по времени — в 0,3–1 с.
    const Peek quick = strafe_peek(3, 1, Strafe::Walk, 0.0);
    EXPECT_EQ(quick.turns().front(), quick.out_at() + kStrafeMinTurn);
}

TEST(PeekStrafe, FairOnlyWhenTheWholePathIsInSight) {
    // Из начала замера: за ящиком скрыт, на всём пути голова на виду и
    // других ящиков он не задевает; у каждой дальности такой выход есть.
    int fair = 0;
    for (int c = 0; c < static_cast<int>(kCrates.size()); ++c)
        for (const int side : {-1, 1}) {
            const Peek p = strafe_peek(c, side, Strafe::Run, 0.5);
            if (!p.fair_from({})) continue;
            ++fair;
            for (Nanoseconds t = p.out_at(); t <= p.back_at(); t += ms(100))
                EXPECT_TRUE(p.visible(t, view_at(head_center(p.enemy_at(t))), {}))
                    << "ящик " << c << " сторона " << side;
        }
    EXPECT_GE(fair, 8);
}

// Перебежка (D-66): от ящика from к ящику to (номер среди остальных той
// же дальности) со скоростью speed.
Peek dash_peek(int from, int to, Dash speed = Dash::Run, Range range = Range::Any) {
    ScriptedRandom rng;
    rng.ints({from, to});
    return Peek::dash(range, speed, kT0, rng);
}

TEST(PeekRun, CrateToCrateAtItsSpeed) {
    // Путь — от тени одного ящика к тени другого той же дальности, по
    // прямой, со скоростью шага, бега или с ножом; до начала и после конца —
    // за ящиками, в пути — не останавливается.
    for (const Dash speed : {Dash::Walk, Dash::Run, Dash::Knife}) {
        const Peek p = dash_peek(0, 0, speed, Range::Near);
        ASSERT_TRUE(p.dash_to().has_value());
        EXPECT_EQ(p.dash_to().value_or(-1), 1) << "другой ящик той же дальности";
        const Crate& a = kCrates.at(0);
        const Crate& b = kCrates.at(1);
        EXPECT_DOUBLE_EQ(p.z_at(kT0), enemy_depth(a));
        Nanoseconds end = kT0;
        while (!p.gone(end))
            end += ms(1);
        EXPECT_NEAR(p.z_at(end), enemy_depth(b), 1e-9);
        const double length = std::hypot(p.x_at(end) - p.x_at(kT0), p.z_at(end) - p.z_at(kT0));
        EXPECT_NEAR(static_cast<double>(end - kT0) / 1e9, length / dash_speed(speed), 0.002);
        // Не останавливается: каждые 100 мс — дальше по пути.
        double last = p.x_at(kT0);
        for (Nanoseconds t = kT0 + ms(100); t < end; t += ms(100)) {
            EXPECT_GT(p.x_at(t), last) << "бежит к ящику справа";
            last = p.x_at(t);
        }
        EXPECT_TRUE(p.fair_from({})) << "ближние ящики по краям — на виду середина пути";
        EXPECT_FALSE(p.in_sight(kT0 + 1, {})) << "в начале — за ящиком";
        EXPECT_TRUE(p.in_sight(kT0 + (end - kT0) / 2, {})) << "в середине — на виду";
    }
    EXPECT_DOUBLE_EQ(dash_speed(Dash::Walk), 3.0);
    EXPECT_DOUBLE_EQ(dash_speed(Dash::Run), 5.5);
    EXPECT_DOUBLE_EQ(dash_speed(Dash::Knife), 6.4);
}

TEST(PeekRun, HiddenPathOrThroughCratesIsNotFair) {
    // Из начала замера у каждой дальности есть честные перебежки; путь
    // сквозь другой ящик или почти весь за ящиками — не честен.
    int unfair = 0;
    for (const Range r : {Range::Near, Range::Mid, Range::Far}) {
        const CrateSpan span = crates_of(r);
        int fair = 0;
        for (int from = span.first; from < span.end; ++from)
            for (int to = span.first; to < span.end - 1; ++to)
                (dash_peek(from, to, Dash::Run, r).fair_from({}) ? fair : unfair) += 1;
        EXPECT_GE(fair, 2) << static_cast<int>(r);
    }
    EXPECT_GE(unfair, 1) << "у ближних ящиков друг за другом путь — за ними";
    // Перебежка занимает оба своих ящика.
    EXPECT_TRUE(dash_peek(0, 0).overlaps(dash_peek(1, 0)));
    EXPECT_FALSE(dash_peek(0, 0).overlaps(dash_peek(5, 5)));
}

TEST(PeekEnemy, FairFromAsideInFrontOfTheCover) {
    // Укрытие и выход — с места игрока: сбоку перед стеной прохода любой
    // выход честен, как из начала замера.
    for (const Spot at : {Spot{-4.0, 1.0}, Spot{3.0, 3.0}, Spot{0.5, -3.0}})
        for (const int side : {0, 1})
            for (const double depth : {0.0, 1.0})
                for (const double out : {0.0, 1.0}) {
                    ScriptedRandom rng;
                    rng.ints({side}).units({depth, out});
                    const Peek p =
                        Peek::start(Arena::Doorway, Range::Any, kT0, ms(1000), false, rng, at);
                    EXPECT_TRUE(p.fair_from(at)) << at.x << " " << at.z << " " << side;
                }
    // На площадке сбоку — у большинства ящиков хоть одна сторона.
    const Spot aside{-6.0, 2.0};
    int crates_fair = 0;
    for (int c = 0; c < static_cast<int>(kCrates.size()); ++c) {
        bool fair = false;
        for (const int side : {0, 1}) {
            ScriptedRandom rng;
            rng.ints({side, c}).units({0.0});
            fair = fair || Peek::start(Arena::Yard, Range::Any, kT0, ms(1000), false, rng, aside)
                               .fair_from(aside);
        }
        crates_fair += fair ? 1 : 0;
    }
    EXPECT_GE(crates_fair, 9);
}

TEST(PeekEnemy, EyesInsideTheEnemyIsNoHit) {
    // Противник прошёл сквозь игрока: луч изнутри коробки — не попадание.
    const Peek p = right_peek();
    const Nanoseconds t = kT0 + ms(900);
    const Spot inside{p.x_at(t), p.z()};
    for (const double yaw : {0.0, 90.0, 180.0, -90.0})
        EXPECT_EQ(p.hit(t, {.yaw = yaw}, inside), PeekHit::None) << yaw;
    EXPECT_FALSE(p.shot(t, {}, inside));
}

TEST(PeekEnemy, IdleNeverComesOut) {
    const Peek p = Peek::idle(Arena::Yard, kT0);
    EXPECT_FALSE(p.present(kT0 - ms(1)));
    EXPECT_FALSE(p.present(kT0));
    EXPECT_TRUE(p.gone(kT0));
}

TEST(PeekEnemy, NotFairFromBehindTheCover) {
    // Игрок зашёл за стену прохода: выход оттуда не честен — в начале
    // противник уже виден.
    const Peek p = right_peek();
    EXPECT_FALSE(p.fair_from({p.x_at(kT0), p.z() - 0.6}));
}

TEST(PeekEnemy, ExistsOnlyDuringItsPeek) {
    // D-60: до выхода и после ухода противника нет — ни на экране, ни для
    // выстрела, даже если игрок зашёл за укрытие.
    const Peek p = right_peek();
    const Spot behind{p.x_at(kT0), p.z() - 0.6};
    const View at_him = view_at(head_center(p.enemy_at(kT0)), behind);
    EXPECT_FALSE(p.present(kT0 - ms(1)));
    EXPECT_FALSE(p.visible(kT0 - ms(1), at_him, {}, behind));
    EXPECT_EQ(p.hit(kT0 - ms(1), at_him, behind), PeekHit::None);
    EXPECT_EQ(p.hit(kT0 + ms(1), at_him, behind), PeekHit::Head) << "вышел — есть";
    EXPECT_FALSE(p.present(kT0 + ms(3000)));
    EXPECT_EQ(p.hit(kT0 + ms(3000), at_him, behind), PeekHit::None);
}

TEST(PeekEnemy, OverlapsOnlyAtTheSamePlaceAndTime) {
    const Peek a = yard_peek(3, 1, 0.0);
    EXPECT_TRUE(a.overlaps(yard_peek(3, -1, 1.0))) << "тот же ящик";
    EXPECT_FALSE(a.overlaps(yard_peek(4, 1, 0.0))) << "другой ящик";
    ScriptedRandom later;
    later.ints({1, 3});
    const Peek after = Peek::start(Arena::Yard, Range::Any, kT0 + ms(5000), ms(1000), false, later);
    EXPECT_FALSE(a.overlaps(after)) << "первый уже ушёл";
    ScriptedRandom deep;
    deep.ints({0}).units({1.0});
    const Peek far_side = Peek::start(Arena::Doorway, Range::Any, kT0, ms(1000), false, deep);
    EXPECT_FALSE(right_peek().overlaps(far_side)) << "у прохода на другой глубине";
    EXPECT_TRUE(right_peek().overlaps(right_peek(true)));
}

TEST(PeekWalk, StepsAtWalkSpeedRelativeToView) {
    const Scene& yard = scene_of(Arena::Yard);
    const Spot ahead = walked({}, kWalkForward, 0.0, ms(1000), yard);
    EXPECT_NEAR(ahead.x, 0.0, 1e-9);
    EXPECT_NEAR(ahead.z, kWalkSpeed, 1e-9);
    const Spot right = walked({}, kWalkRight, 90.0, ms(200), yard);
    EXPECT_NEAR(right.x, 0.0, 1e-9) << "взгляд вдоль +x: вправо — к началу замера";
    EXPECT_NEAR(right.z, -1.0, 1e-9);
    const Spot diagonal = walked({}, kWalkForward | kWalkLeft, 0.0, ms(400), yard);
    EXPECT_NEAR(std::hypot(diagonal.x, diagonal.z), 2.0, 1e-9) << "по диагонали — та же";
    EXPECT_LT(diagonal.x, 0.0);
    EXPECT_EQ(walked({1, 2}, kWalkForward | kWalkBack, 0.0, ms(1000), yard), (Spot{1, 2}))
        << "вперёд и назад разом — стоит";
    EXPECT_EQ(walked({1, 2}, kWalkForward, 0.0, 0, yard), (Spot{1, 2}));
    EXPECT_NEAR(walked({}, kWalkForward, 0.0, ms(1000), yard, 1.7).z, 1.7, 1e-9)
        << "скорость — заданная";
    EXPECT_EQ(walked({0, 0, 1.15}, kWalkForward, 0.0, 0, yard).eye, 1.15) << "глаза — как были";
}

// ---- Присед и прыжок (D-68) ----

TEST(PeekCrouch, CrouchLowersEyesSmoothlyAndSlowsTheStep) {
    Stance s;
    EXPECT_DOUBLE_EQ(eye_height(s), kEyeHeight);
    EXPECT_DOUBLE_EQ(walk_speed(s), kWalkSpeed);
    s = stepped(s, kWalkCrouch, ms(100));
    EXPECT_NEAR(s.crouch, 0.5, 1e-9) << "присед — за 0,2 с";
    s = stepped(s, kWalkCrouch, ms(200));
    EXPECT_DOUBLE_EQ(s.crouch, 1.0);
    EXPECT_NEAR(eye_height(s), 46.0 * kCs2Unit, 1e-9) << "46 единиц CS2 вместо 64";
    EXPECT_NEAR(walk_speed(s), kWalkSpeed * 0.34, 1e-9) << "CS2: 85 из 250 единиц/с";
    s = stepped(s, 0, ms(100));
    EXPECT_NEAR(s.crouch, 0.5, 1e-9) << "встаёт — так же";
    EXPECT_EQ(stepped(s, 0, ms(1000)), Stance{});
}

TEST(PeekCrouch, JumpRisesByCs2HeightAndLandsOnce) {
    // sv_jump_impulse 301,99338 и sv_gravity 800: высота — 57 единиц CS2, в
    // воздухе — 2v/g ≈ 0,755 с.
    Stance s = stepped({}, kWalkJump, 0);
    ASSERT_TRUE(airborne(s));
    double top = 0.0;
    Nanoseconds air = 0;
    while (airborne(s) && air < ms(2000)) {
        s = stepped(s, kWalkJump, ms(1));  // прыжок зажат
        top = std::max(top, s.lift);
        air += ms(1);
    }
    EXPECT_NEAR(top, 57.0 * kCs2Unit, 1e-3);
    EXPECT_NEAR(static_cast<double>(air) / 1e9, 2 * kJumpSpeed / kGravity, 0.002);
    EXPECT_NEAR(kEyeHeight + top, 121.0 * kCs2Unit, 1e-3) << "глаза в верхней точке";
    s = stepped(s, kWalkJump, ms(100));
    EXPECT_FALSE(airborne(s)) << "зажатый прыжок после приземления не повторяется";
    s = stepped(stepped(s, 0, ms(10)), kWalkJump, ms(10));
    EXPECT_TRUE(airborne(s)) << "отпустил и нажал — снова";
    s = stepped(stepped(s, 0, ms(10)), kWalkJump, ms(10));
    EXPECT_NEAR(s.rise, kJumpSpeed - kGravity * 0.03, 1e-9) << "в воздухе нового прыжка нет";
    EXPECT_NEAR(eye_height(s), kEyeHeight + s.lift, 1e-12);
}

TEST(PeekCrouch, CrouchInTheAirLowersEyesFromTheLift) {
    const Stance s = stepped({}, kWalkJump | kWalkCrouch, ms(200));
    EXPECT_DOUBLE_EQ(s.crouch, 1.0);
    EXPECT_NEAR(eye_height(s), kEyeHeight - kCrouchDrop + s.lift, 1e-12);
    EXPECT_GT(s.lift, 0.0);
}

TEST(PeekWalk, WallsStopAndSlide) {
    const Scene& doorway = scene_of(Arena::Doorway);
    // В стену прохода — упор на радиусе игрока.
    const Spot wall = walked({3.0, 0.0}, kWalkForward, 0.0, ms(2000), doorway);
    EXPECT_NEAR(wall.x, 3.0, 1e-9);
    EXPECT_NEAR(wall.z, kWallNear - kPlayerRadius, 0.06);
    // В проход — насквозь.
    EXPECT_GT(walked({}, kWalkForward, 0.0, ms(1500), doorway).z, kWallFar);
    // Наискось в стену — скользит вдоль неё.
    const Spot slide = walked({3.0, 4.0}, kWalkForward, 45.0, ms(400), doorway);
    EXPECT_NEAR(slide.z, kWallNear - kPlayerRadius, 0.06);
    EXPECT_GT(slide.x, 4.0);
    // Край сцены — стена: дальше не уйти.
    const Spot back = walked({}, kWalkBack, 0.0, ms(10'000), doorway);
    EXPECT_GT(back.z, doorway.floor.min.z);
    // Два прохода (D-66): в каждый — насквозь, посередине и сбоку — стена.
    const Scene& doors = scene_of(Arena::Doors);
    for (const double x : {-kDoorsOffset, kDoorsOffset})
        EXPECT_GT(walked({x, 0.0}, kWalkForward, 0.0, ms(1500), doors).z, kWallFar) << x;
    for (const double x : {0.0, 6.0})
        EXPECT_NEAR(walked({x, 0.0}, kWalkForward, 0.0, ms(2000), doors).z,
                    kWallNear - kPlayerRadius, 0.06)
            << x;
    // Ящик площадки — препятствие.
    const Crate& c = kCrates.front();
    const Spot crate = walked({c.x, 0.0}, kWalkForward, 0.0, ms(3000), scene_of(Arena::Yard));
    EXPECT_NEAR(crate.z, c.z - kCrateHalfDepth - kPlayerRadius, 0.06);
}

}  // namespace
}  // namespace aim::core
