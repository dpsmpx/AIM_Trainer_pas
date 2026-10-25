#include "app/peek_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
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

// Какие грани коробки рисовать: все, только лицевые (к игроку, −z) или
// остальные.
enum class Faces : std::uint8_t { All, Front, Rest };

void draw_box(Canvas& c, const Box& b, core::Rgba color, core::View view, core::Field field,
              core::Spot at, Faces which = Faces::All) {
    const Vec3 eye = core::eye(at);
    for (const Face& f : faces(b)) {
        const bool front = f.normal.z < 0;
        if ((which == Faces::Front && !front) || (which == Faces::Rest && front)) continue;
        // Только грани к игроку: глаз — с наружной стороны грани.
        const Vec3& p = f.corners.at(0);
        const double side =
            (eye.x - p.x) * f.normal.x + (eye.y - p.y) * f.normal.y + (eye.z - p.z) * f.normal.z;
        if (side <= 0.0) continue;
        std::array<Vec3, 4> in_view{};
        for (std::size_t i = 0; i < 4; ++i)
            in_view.at(i) = core::to_view(f.corners.at(i), view, at);
        std::vector<IntPoint> points;
        for (const Vec3& v : clipped(in_view))
            if (const std::optional<core::Vec2> s = core::project_view(v, field))
                points.push_back({round_int(s->x), round_int(s->y)});
        if (points.size() >= 3) c.fill_polygon_sharp(points, shaded(color, f.normal));
    }
}

// Расстояние от глаз до ближней точки коробки: порядок отрисовки.
double distance_to(const Box& b, Vec3 eye) {
    const Vec3 n = core::nearest_on(b, eye);
    return std::hypot(eye.x - n.x, eye.y - n.y, eye.z - n.z);
}

}  // namespace

void render_peek(Canvas& c, const core::Theme& theme, const core::Game& game,
                 core::Nanoseconds now) {
    const core::View view = game.view();
    const core::Field f = game.field();
    const core::Spot at = game.spot();
    const core::Scene& scene = core::scene_of(game.options().arena);
    c.clear(theme.background);
    // Пол — под всем, края сцены — за всем, что внутри.
    draw_box(c, scene.floor, theme.scene_floor, view, f, at);
    for (const Box& b : scene.bounds)
        draw_box(c, b, theme.scene_far, view, f, at);
    // Признак (D-86): тень на полу — до укрытий, часть за углом они закроют.
    // У круга (D-103) шаги — без опции и без тени.
    for (const core::Game::Enemy3D& e : game.enemies())
        if (game.options().cue && e.cue_peek && game.cue_shown(e, now))
            draw_box(c, e.cue_peek->shadow(), shaded(theme.scene_floor, {0, -1, 0}), view, f, at);
    // Препятствия и противники — от дальних к ближним (порядок художника):
    // коробки не пересекаются, и ближняя точка коробки задаёт порядок.
    struct Item {
        double distance = 0.0;
        Box box;
        core::Rgba color;
        std::optional<Box> head;
    };
    const Vec3 eye = core::eye(at);
    // Здание (D-103): игрок всегда перед фасадом, противники — за ним, лицевые
    // грани кусков фасада — в одной плоскости: сперва противники, затем
    // откосы и подоконники всех кусков, затем лицевые грани — они закрывают
    // внутренние грани соседей (порядок по ближней точке их путает).
    const bool facade = game.options().arena == core::Arena::Facade;
    std::vector<Item> items;
    items.reserve(scene.obstacles.size() + game.enemies().size());
    if (!facade)
        for (const Box& b : scene.obstacles)
            items.push_back({distance_to(b, eye), b, theme.scene_wall, std::nullopt});
    for (const core::Game::Enemy3D& e : game.enemies()) {
        if (!e.peek.present(now)) continue;
        const core::Enemy body = e.peek.enemy_at(now);
        items.push_back({distance_to(body.body, eye), body.body, theme.enemy, body.head});
    }
    std::sort(items.begin(), items.end(),
              [](const Item& a, const Item& b) { return a.distance > b.distance; });
    for (const Item& item : items) {
        draw_box(c, item.box, item.color, view, f, at);
        if (item.head) draw_box(c, *item.head, shaded(theme.enemy, {0, -1, 0}), view, f, at);
    }
    if (facade) {
        for (const Faces which : {Faces::Rest, Faces::Front})
            for (const Box& b : scene.obstacles)
                draw_box(c, b, theme.scene_wall, view, f, at, which);
    }
    // Префайр (D-67): метка на углу укрытия, из-за которого выйдет
    // противник, — на высоте головы (у здания — над полом его этажа, D-103);
    // у ждущего выхода нет.
    if (game.options().prefire) {
        for (const core::Game::Enemy3D& e : game.enemies()) {
            if (e.waiting) continue;
            const Vec3 corner = e.peek.exit_corner();
            const std::optional<core::Vec2> low = core::project(corner, view, f, at);
            const std::optional<core::Vec2> high = core::project(
                {corner.x, corner.y + core::kHeadTop - core::kBodyHeight, corner.z}, view, f, at);
            if (!low || !high) continue;
            c.line(round_int(low->x), round_int(low->y), round_int(high->x), round_int(high->y),
                   {.color = theme.prefire, .width = 4});
        }
    }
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
