#include "app/peek_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "app/draw_util.h"
#include "core/peek.h"

namespace aim::app {

namespace {

using core::Box;
using core::Vec3;

// Грань коробки: углы по кругу и наружная нормаль.
struct Face {
    std::array<Vec3, 4> corners;
    Vec3 normal;
};

std::array<Face, 6> faces(const Box& b) {
    const Vec3& lo = b.min;
    const Vec3& hi = b.max;
    return {{
        {{{{lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z}}},
         {0, 0, -1}},  // к игроку
        {{{{lo.x, lo.y, hi.z}, {lo.x, hi.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, lo.y, hi.z}}},
         {0, 0, 1}},
        {{{{lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z}, {lo.x, lo.y, hi.z}}},
         {-1, 0, 0}},
        {{{{hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {hi.x, hi.y, lo.z}}},
         {1, 0, 0}},
        {{{{lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z}}},
         {0, 1, 0}},
        {{{{lo.x, lo.y, lo.z}, {lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, lo.y, lo.z}}},
         {0, -1, 0}},
    }};
}

// Свет сверху и чуть сбоку: верх светлее, бока и перед — темнее.
core::Rgba shaded(core::Rgba c, Vec3 normal) {
    const double light = normal.y > 0 ? 1.0 : normal.y < 0 ? 0.55 : normal.x != 0 ? 0.72 : 0.86;
    const auto k = [&](std::uint8_t v) {
        return static_cast<std::uint8_t>(std::clamp(std::lround(v * light), 0L, 255L));
    };
    return {k(c.r), k(c.g), k(c.b), c.a};
}

// Многоугольник в системе взгляда, обрезанный по ближней плоскости
// (Сазерленд — Ходжмен по одной плоскости).
std::vector<Vec3> clipped(const std::array<Vec3, 4>& poly) {
    std::vector<Vec3> out;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const Vec3& a = poly.at(i);
        const Vec3& b = poly.at((i + 1) % poly.size());
        const bool a_in = a.z >= core::kNearPlane;
        const bool b_in = b.z >= core::kNearPlane;
        if (a_in) out.push_back(a);
        if (a_in != b_in) {
            const double t = (core::kNearPlane - a.z) / (b.z - a.z);
            out.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, core::kNearPlane});
        }
    }
    return out;
}

void draw_box(Canvas& c, const Box& b, core::Rgba color, core::View view, core::Field field) {
    const Vec3 eye = core::eye();
    for (const Face& f : faces(b)) {
        // Только грани к игроку: глаз — с наружной стороны грани.
        const Vec3& p = f.corners.at(0);
        const double side =
            (eye.x - p.x) * f.normal.x + (eye.y - p.y) * f.normal.y + (eye.z - p.z) * f.normal.z;
        if (side <= 0.0) continue;
        std::array<Vec3, 4> in_view{};
        for (std::size_t i = 0; i < 4; ++i)
            in_view.at(i) = core::to_view(f.corners.at(i), view);
        std::vector<IntPoint> points;
        for (const Vec3& v : clipped(in_view))
            if (const std::optional<core::Vec2> s = core::project_view(v, field))
                points.push_back({round_int(s->x), round_int(s->y)});
        if (points.size() >= 3) c.fill_polygon_sharp(points, shaded(color, f.normal));
    }
}

}  // namespace

void render_peek(Canvas& c, const core::Theme& theme, const core::Game& game,
                 core::Nanoseconds now) {
    const core::View view = game.view();
    const core::Field f = game.field();
    c.clear(theme.background);
    draw_box(c, core::kFloor, theme.scene_floor, view, f);
    draw_box(c, core::kBackWall, theme.scene_far, view, f);
    if (const std::optional<core::Peek>& peek = game.peek()) {
        const core::Enemy e = peek->enemy_at(now);
        draw_box(c, e.body, theme.enemy, view, f);
        draw_box(c, e.head, shaded(theme.enemy, {0, -1, 0}), view, f);
    }
    draw_box(c, core::kLeftWall, theme.scene_wall, view, f);
    draw_box(c, core::kRightWall, theme.scene_wall, view, f);
    // Прицел: крест с промежутком и точка, с тёмной обводкой.
    const int x = f.w / 2;
    const int y = f.h / 2;
    for (const auto& [pen, grow] : {std::pair{Pen{.color = theme.background, .width = 4}, 1},
                                    std::pair{Pen{.color = theme.text, .width = 2}, 0}}) {
        c.line(x - 12 - grow, y, x - 4 + grow, y, pen);
        c.line(x + 4 - grow, y, x + 12 + grow, y, pen);
        c.line(x, y - 12 - grow, x, y - 4 + grow, pen);
        c.line(x, y + 4 - grow, x, y + 12 + grow, pen);
    }
    c.fill_circle(x, y, 1, theme.text);
}

}  // namespace aim::app
