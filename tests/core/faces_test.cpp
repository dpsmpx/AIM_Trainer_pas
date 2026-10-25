// Грани 3D-сцены с координатами текстуры (D-104): клетки граней, повтор
// узора по сцене, узор на грань целиком, обрезка по ближней плоскости.

#include "core/faces.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace aim::core {
namespace {

TEST(Faces, BoxFacesLieOnTheirPlanesNormalsOutward) {
    const Box b{{-1, 0, 2}, {3, 2, 5}};
    const Vec3 mid{1, 1, 3.5};
    for (const BoxFace& f : box_faces(b)) {
        for (const Vec3& p : f.corners) {
            const double side = (p.x - mid.x) * f.normal.x + (p.y - mid.y) * f.normal.y +
                                (p.z - mid.z) * f.normal.z;
            EXPECT_GT(side, 0.0) << "наружу от середины";
        }
        // Все углы — в одной плоскости поперёк нормали.
        const Vec3& c0 = f.corners[0];
        for (const Vec3& p : f.corners)
            EXPECT_DOUBLE_EQ(
                (p.x - c0.x) * f.normal.x + (p.y - c0.y) * f.normal.y + (p.z - c0.z) * f.normal.z,
                0.0);
    }
}

TEST(Faces, SceneCellsRepeatThePatternBySceneMeters) {
    // Пол площадки 30 × 60 м клетками по 2 м — 450 клеток; координаты — по
    // сцене через 8 м, соседние клетки — с общими углами.
    const Box floor{{-15, -0.1, -5}, {15, 0, 55}};
    const BoxFace top = box_faces(floor)[4];
    const std::vector<TexQuad> cells = face_cells(top, floor, 8.0, 2.0);
    ASSERT_EQ(cells.size(), 450U);
    for (const TexQuad& q : cells)
        for (const TexCorner& c : q) {
            EXPECT_NEAR(c.u, c.p.x / 8.0 + kTexOffset, 1e-9);
            EXPECT_NEAR(c.v, -c.p.z / 8.0 + kTexOffset, 1e-9);
            EXPECT_GE(c.u, 0.0);
            EXPECT_GE(c.v, 0.0);
        }
    EXPECT_EQ(cells[0][1].p, cells[1][0].p) << "соседние клетки — встык";
    // Стена поперёк z: вдоль — x, вниз — −y; поперёк x: вдоль — z.
    const Box wall{{-12, 0, 5}, {-1, 2.6, 6}};
    const TexCorner front = tex_corner({-3, 2, 5}, {0, 0, -1}, wall, 4.0);
    EXPECT_NEAR(front.u, -3 / 4.0 + kTexOffset, 1e-12);
    EXPECT_NEAR(front.v, -2 / 4.0 + kTexOffset, 1e-12);
    const TexCorner side = tex_corner({-1, 1, 5.5}, {1, 0, 0}, wall, 4.0);
    EXPECT_NEAR(side.u, 5.5 / 4.0 + kTexOffset, 1e-12);
}

TEST(Faces, WholeFacePatternFromEdgeToEdgeTopDown) {
    // Ящик и противник: узор на грань целиком, у стены — сверху вниз, с
    // отступом в полтекселя.
    const Box crate{{1, 0, 4}, {3, 2, 5}};
    const BoxFace front = box_faces(crate)[0];
    const std::vector<TexQuad> cells = face_cells(front, crate, 0.0, 1.0);
    ASSERT_EQ(cells.size(), 4U) << "грань 2 × 2 м — клетками по 1 м";
    const TexCorner top_left = tex_corner({1, 2, 4}, {0, 0, -1}, crate, 0.0);
    EXPECT_NEAR(top_left.u, kTexInset, 1e-12);
    EXPECT_NEAR(top_left.v, kTexInset, 1e-12);
    const TexCorner bottom_right = tex_corner({3, 0, 4}, {0, 0, -1}, crate, 0.0);
    EXPECT_NEAR(bottom_right.u, 1.0 - kTexInset, 1e-12);
    EXPECT_NEAR(bottom_right.v, 1.0 - kTexInset, 1e-12);
    const TexCorner top_near = tex_corner({1, 2, 4}, {0, 1, 0}, crate, 0.0);
    EXPECT_NEAR(top_near.v, 1.0 - kTexInset, 1e-12) << "верх: ближний край — низ узора";
    const TexCorner mid_side = tex_corner({3, 1, 4.5}, {1, 0, 0}, crate, 0.0);
    EXPECT_NEAR(mid_side.u, 0.5, 1e-12);
    EXPECT_NEAR(mid_side.v, 0.5, 1e-12);
}

TEST(Faces, CellsNearTheEyesAreFinerAndStillCoverTheFace) {
    // Пол 30 × 60 м: с глазами в начале замера клетки у них мельче, вдали —
    // по 2 м; вместе — вся грань.
    const Box floor{{-15, -0.1, -5}, {15, 0, 55}};
    const BoxFace top = box_faces(floor)[4];
    const std::vector<TexQuad> cells = face_cells(top, floor, 8.0, 2.0, eye());
    EXPECT_GT(cells.size(), 450U);
    double area = 0.0;
    double smallest = 1e9;
    double far_side = 0.0;
    for (const TexQuad& q : cells) {
        const double w = std::abs(q[1].p.x - q[0].p.x);
        const double d = std::abs(q[3].p.z - q[0].p.z);
        area += w * d;
        smallest = std::min(smallest, w);
        if (q[0].p.z > 40) far_side = std::max(far_side, w);
    }
    EXPECT_NEAR(area, 30.0 * 60.0, 1e-6);
    EXPECT_GE(smallest, kMinCell - 1e-9);
    EXPECT_LT(smallest, 1.0) << "у глаз — мельче";
    EXPECT_NEAR(far_side, 2.0, 1e-9) << "вдали — по 2 м";
}

TEST(Faces, NearClipCarriesTextureCoordinates) {
    // Ребро через ближнюю плоскость: новая вершина — на ней, координаты
    // текстуры — в той же доле ребра.
    const std::vector<ViewCorner> quad{{{-1, 0, -1}, 0.0, 0.0},
                                       {{1, 0, -1}, 1.0, 0.0},
                                       {{1, 0, 3}, 1.0, 4.0},
                                       {{-1, 0, 3}, 0.0, 4.0}};
    const std::vector<ViewCorner> out = clip_near(quad);
    ASSERT_EQ(out.size(), 4U);
    for (const ViewCorner& c : out)
        EXPECT_GE(c.c.z, kNearPlane - 1e-12);
    const double t = (kNearPlane + 1.0) / 4.0;
    EXPECT_NEAR(out[0].c.z, kNearPlane, 1e-12);
    EXPECT_NEAR(out[0].v, 4.0 * t, 1e-12);
    EXPECT_NEAR(out[0].u, 1.0, 1e-12);
    EXPECT_TRUE(clip_near(std::vector<ViewCorner>{
                              {{0, 0, -2}, 0, 0}, {{1, 0, -2}, 0, 0}, {{1, 1, -2}, 0, 0}})
                    .empty())
        << "за спиной — ничего";
}

TEST(Faces, ScreenClipKeepsTheWindowAndRebasesTexture) {
    // Треугольник далеко за краями окна 800 × 600: остаётся часть в окне,
    // координаты текстуры — линейно, сдвинуты на целое к нулю (узор тот же).
    const std::vector<ScreenCorner> tri{
        {-1000, 300, 70.0, 66.5}, {1800, 300, 77.0, 66.5}, {400, 5000, 73.5, 80.5}};
    const std::vector<ScreenCorner> out = clip_rect(tri, 0, 0, 800, 600);
    ASSERT_GE(out.size(), 3U);
    double min_u = 1e9;
    double min_v = 1e9;
    for (const ScreenCorner& c : out) {
        EXPECT_GE(c.x, -1e-9);
        EXPECT_LE(c.x, 800 + 1e-9);
        EXPECT_GE(c.y, -1e-9);
        EXPECT_LE(c.y, 600 + 1e-9);
        min_u = std::min(min_u, c.u);
        min_v = std::min(min_v, c.v);
    }
    EXPECT_GE(min_u, 0.0);
    EXPECT_LT(min_u, 1.0);
    EXPECT_GE(min_v, 0.0);
    EXPECT_LT(min_v, 1.0);
    // Точка (0, 300) — на верхнем ребре в доле 1000/2800: u = 70 + 7 · доля,
    // минус целое; доли — те же.
    const auto left = std::ranges::find_if(out, [](const ScreenCorner& c) {
        return std::abs(c.x) < 1e-9 && std::abs(c.y - 300) < 1e-9;
    });
    ASSERT_NE(left, out.end());
    EXPECT_NEAR(left->u - std::floor(left->u), 0.5, 1e-9) << "70 + 2,5 — доля 0,5";
    EXPECT_TRUE(
        clip_rect(std::vector<ScreenCorner>{{-50, -50, 0, 0}, {-10, -50, 0, 0}, {-10, -10, 0, 0}},
                  0, 0, 800, 600)
            .empty())
        << "вне окна — ничего";
}

TEST(Faces, PatternFadesWithDistance) {
    EXPECT_DOUBLE_EQ(tex_fade(5.0), 1.0);
    EXPECT_DOUBLE_EQ(tex_fade(kTexFadeFrom), 1.0);
    EXPECT_DOUBLE_EQ(tex_fade((kTexFadeFrom + kTexFadeTo) / 2), 0.5);
    EXPECT_DOUBLE_EQ(tex_fade(kTexFadeTo), 0.0);
    EXPECT_DOUBLE_EQ(tex_fade(50.0), 0.0);
    // Непрозрачность — тоже линейно вдоль обрезанного ребра.
    const std::vector<ScreenCorner> tri{
        {-100, 0, 0, 0, 0.0}, {100, 0, 0, 0, 1.0}, {0, 100, 0, 0, 1.0}};
    for (const ScreenCorner& c : clip_rect(tri, 0, 0, 800, 600))
        if (c.y == 0.0 && c.x == 0.0) {
            EXPECT_NEAR(c.a, 0.5, 1e-12);
        }
}

TEST(Faces, EverySceneFaceHasNonNegativeSceneCoordinates) {
    for (const Arena a : {Arena::Doorway, Arena::Yard, Arena::Doors, Arena::Ring, Arena::Facade}) {
        const Scene& s = scene_of(a);
        std::vector<Box> boxes = s.bounds;
        boxes.insert(boxes.end(), s.obstacles.begin(), s.obstacles.end());
        boxes.push_back(s.floor);
        for (const Box& b : boxes)
            for (const BoxFace& f : box_faces(b))
                for (const TexQuad& q : face_cells(f, b, 4.0, 2.0))
                    for (const TexCorner& c : q) {
                        EXPECT_GE(c.u, 0.0);
                        EXPECT_GE(c.v, 0.0);
                    }
    }
}

}  // namespace
}  // namespace aim::core
