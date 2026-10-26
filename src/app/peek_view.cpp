#include "app/peek_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

#include "app/draw_util.h"
#include "core/faces.h"
#include "core/peek.h"
#include "core/texture_art.h"

namespace aim::app {

namespace {

using core::Box;
using core::Vec3;

// Свет сверху и чуть сбоку: верх светлее, бока и перед — темнее.
core::Rgba shaded(core::Rgba c, Vec3 normal) {
    const double light = normal.y > 0 ? 1.0 : normal.y < 0 ? 0.55 : normal.x != 0 ? 0.72 : 0.86;
    const auto k = [&](std::uint8_t v) {
        return static_cast<std::uint8_t>(std::clamp(std::lround(v * light), 0L, 255L));
    };
    return {k(c.r), k(c.g), k(c.b), c.a};
}

// Какие грани коробки рисовать: все, только лицевые (к игроку, −z) или
// остальные.
enum class Faces : std::uint8_t { All, Front, Rest };

// Узор коробки (D-104): текстура и сколько метров сцены на неё (0 — на
// грань целиком); клетки граней — не больше cell метров. Без текстуры —
// плоско, как прежде.
struct Look {
    SDL_Texture* texture = nullptr;
    double meters = 0.0;
    double cell = 2.0;
};

// Узор поверхности surface набора set в цвете base — из кэша холста.
Look look_of(Canvas& c, core::TextureSet set, core::Surface surface, core::Rgba base) {
    if (set == core::TextureSet::None) return {};
    const std::uint64_t key = (static_cast<std::uint64_t>(set) << 56U) |
                              (static_cast<std::uint64_t>(surface) << 48U) |
                              (static_cast<std::uint64_t>(base.r) << 16U) |
                              (static_cast<std::uint64_t>(base.g) << 8U) | base.b;
    SDL_Texture* t = c.image(key, [&] { return core::make_texture(set, surface, base); });
    const double meters = core::texture_meters(surface);
    // Узор по сцене — клетками по 2 м, ящик — по 1 м, противник — грань
    // целиком: внутри клетки текстура без перспективы почти не плывёт (§10).
    const bool enemy = surface == core::Surface::Body || surface == core::Surface::Head;
    return {.texture = t, .meters = meters, .cell = meters > 0 ? 2.0 : enemy ? 100.0 : 1.0};
}

void draw_box(Canvas& c, const Box& b, core::Rgba color, core::View view, core::Field field,
              core::Spot at, Faces which = Faces::All, const Look& look = {}) {
    const Vec3 eye = core::eye(at);
    std::vector<TexVertex> vertices;
    std::vector<int> indices;
    for (const core::BoxFace& f : core::box_faces(b)) {
        const bool front = f.normal.z < 0;
        if ((which == Faces::Front && !front) || (which == Faces::Rest && front)) continue;
        // Только грани к игроку: глаза — с наружной стороны грани.
        const Vec3& p = f.corners.at(0);
        const double side =
            (eye.x - p.x) * f.normal.x + (eye.y - p.y) * f.normal.y + (eye.z - p.z) * f.normal.z;
        if (side <= 0.0) continue;
        // Грань цветом роли: без узора — она и есть; с узором — подложка, на
        // стыках клеток разного размера растр оставляет щели.
        std::array<core::ViewCorner, 4> whole{};
        for (std::size_t i = 0; i < 4; ++i)
            whole.at(i) = {core::to_view(f.corners.at(i), view, at), 0.0, 0.0};
        std::vector<IntPoint> points;
        for (const core::ViewCorner& v : core::clip_near(whole))
            if (const std::optional<core::Vec2> s = core::project_view(v.c, field))
                points.push_back({round_int(s->x), round_int(s->y)});
        if (points.size() >= 3) c.fill_polygon_sharp(points, shaded(color, f.normal));
        if (look.texture == nullptr) continue;
        // Узор: клетки грани с координатами текстуры, обрезка и проекция —
        // точками окна без округления (клетки встык без щелей).
        vertices.clear();
        indices.clear();
        for (const core::TexQuad& q : core::face_cells(f, b, look.meters, look.cell, eye)) {
            std::array<core::ViewCorner, 4> in_view{};
            for (std::size_t i = 0; i < 4; ++i)
                in_view.at(i) = {core::to_view(q.at(i).p, view, at), q.at(i).u, q.at(i).v};
            std::vector<core::ScreenCorner> screen;
            for (const core::ViewCorner& v : core::clip_near(in_view))
                if (const std::optional<core::Vec2> s = core::project_view(v.c, field))
                    screen.push_back(
                        {s->x, s->y, v.u, v.v, core::tex_fade(std::hypot(v.c.x, v.c.y, v.c.z))});
            // По полю окна: точки у ближней плоскости уходят далеко за край.
            const auto first = static_cast<int>(vertices.size());
            for (const core::ScreenCorner& s : core::clip_rect(screen, 0.0, 0.0, field.w, field.h))
                vertices.push_back({static_cast<float>(s.x) + 0.5F, static_cast<float>(s.y) + 0.5F,
                                    static_cast<float>(s.u), static_cast<float>(s.v),
                                    static_cast<float>(s.a)});
            for (int i = first + 1; i + 1 < static_cast<int>(vertices.size()); ++i)
                indices.insert(indices.end(), {first, i, i + 1});
        }
        c.textured(vertices, indices, look.texture, shaded({255, 255, 255, 255}, f.normal));
    }
}

// Расстояние от глаз до ближней точки коробки: порядок отрисовки.
double distance_to(const Box& b, Vec3 eye) {
    const Vec3 n = core::nearest_on(b, eye);
    return std::hypot(eye.x - n.x, eye.y - n.y, eye.z - n.z);
}

}  // namespace

void render_peek(Canvas& c, const core::Theme& theme, const core::Game& game, core::Nanoseconds now,
                 core::TextureSet textures) {
    const core::View view = game.view();
    const core::Field f = game.field();
    const core::Spot at = game.spot();
    const core::Arena arena = game.options().arena;
    const core::Scene& scene = core::scene_of(arena);
    // Узоры (D-104): у площадки и круга препятствия — ящики, у прочих —
    // стены; голова противника — темнее тела, как без узора.
    const core::Rgba head_color = shaded(theme.enemy, {0, -1, 0});
    const Look floor = look_of(c, textures, core::Surface::Floor, theme.scene_floor);
    const Look far = look_of(c, textures, core::Surface::Far, theme.scene_far);
    const Look wall =
        look_of(c, textures,
                arena == core::Arena::Yard || arena == core::Arena::Ring ? core::Surface::Crate
                                                                         : core::Surface::Wall,
                theme.scene_wall);
    const Look body_look = look_of(c, textures, core::Surface::Body, theme.enemy);
    const Look head_look = look_of(c, textures, core::Surface::Head, head_color);
    c.clear(theme.background);
    // Пол — под всем, края сцены — за всем, что внутри.
    draw_box(c, scene.floor, theme.scene_floor, view, f, at, Faces::All, floor);
    for (const Box& b : scene.bounds)
        draw_box(c, b, theme.scene_far, view, f, at, Faces::All, far);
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
        const Look* look = nullptr;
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
            items.push_back({distance_to(b, eye), b, theme.scene_wall, std::nullopt, &wall});
    for (const core::Game::Enemy3D& e : game.enemies()) {
        if (!e.peek.present(now)) continue;
        const core::Enemy body = e.peek.enemy_at(now);
        items.push_back(
            {distance_to(body.body, eye), body.body, theme.enemy, body.head, &body_look});
    }
    std::sort(items.begin(), items.end(),
              [](const Item& a, const Item& b) { return a.distance > b.distance; });
    for (const Item& item : items) {
        draw_box(c, item.box, item.color, view, f, at, Faces::All, *item.look);
        if (item.head) draw_box(c, *item.head, head_color, view, f, at, Faces::All, head_look);
    }
    if (facade) {
        for (const Faces which : {Faces::Rest, Faces::Front})
            for (const Box& b : scene.obstacles)
                draw_box(c, b, theme.scene_wall, view, f, at, which, wall);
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
