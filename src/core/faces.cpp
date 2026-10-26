#include "core/faces.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace aim::core {

namespace {

Vec3 along(Vec3 a, Vec3 b, double t) {
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
}

double length(Vec3 a, Vec3 b) {
    return std::hypot(b.x - a.x, b.y - a.y, b.z - a.z);
}

}  // namespace

std::array<BoxFace, 6> box_faces(const Box& b) {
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

TexCorner tex_corner(Vec3 p, Vec3 normal, const Box& b, double meters) {
    // Оси узора на грани: у пола и верха — x и вглубь к игроку (−z: узор
    // читается, когда смотришь вперёд), у стены поперёк z — x и вниз, у
    // стены поперёк x — z и вниз.
    const bool flat = normal.y != 0.0;
    const bool across_x = normal.x != 0.0;
    const double a = across_x ? p.z : p.x;
    const double b_axis = flat ? -p.z : -p.y;
    if (meters > 0.0) return {p, a / meters + kTexOffset, b_axis / meters + kTexOffset};
    // На грань целиком: от края коробки к краю, у стены — сверху вниз.
    const double a_lo = across_x ? b.min.z : b.min.x;
    const double a_hi = across_x ? b.max.z : b.max.x;
    const double b_lo = flat ? -b.max.z : -b.max.y;
    const double b_hi = flat ? -b.min.z : -b.min.y;
    const auto share = [](double x, double lo, double hi) {
        const double t = hi > lo ? (x - lo) / (hi - lo) : 0.0;
        return kTexInset + std::clamp(t, 0.0, 1.0) * (1.0 - 2.0 * kTexInset);
    };
    return {p, share(a, a_lo, a_hi), share(b_axis, b_lo, b_hi)};
}

std::vector<TexQuad> face_cells(const BoxFace& f, const Box& b, double meters, double cell,
                                std::optional<Vec3> eye) {
    // Грань — прямоугольник: стороны — от угла 0 к углам 1 и 3; точка грани
    // — по долям s, t этих сторон.
    const Vec3& c0 = f.corners.at(0);
    const Vec3& c1 = f.corners.at(1);
    const Vec3& c3 = f.corners.at(3);
    const double side_a = length(c0, c1);
    const double side_b = length(c0, c3);
    const auto at = [&](double s, double t) {
        const Vec3 a = along(c0, c1, s);
        return Vec3{a.x + (c3.x - c0.x) * t, a.y + (c3.y - c0.y) * t, a.z + (c3.z - c0.z) * t};
    };
    const auto corner = [&](double s, double t) {
        return tex_corner(at(s, t), f.normal, b, meters);
    };
    // Клетка s0…s1 × t0…t1: у глаз — делится на четыре, пока сторона больше
    // расстояния до неё / kCellDetail (не мельче kMinCell). Делёж — стеком,
    // в порядке сетки: ближняя четверть — первой.
    struct Rect {
        double s0;
        double s1;
        double t0;
        double t1;
    };
    const int na = std::max(1, static_cast<int>(std::ceil(side_a / cell - 1e-9)));
    const int nb = std::max(1, static_cast<int>(std::ceil(side_b / cell - 1e-9)));
    std::vector<TexQuad> out;
    out.reserve(static_cast<std::size_t>(na) * static_cast<std::size_t>(nb));
    std::vector<Rect> pending;
    for (int j = 0; j < nb; ++j)
        for (int i = 0; i < na; ++i) {
            pending.push_back({static_cast<double>(i) / na, static_cast<double>(i + 1) / na,
                               static_cast<double>(j) / nb, static_cast<double>(j + 1) / nb});
            while (!pending.empty()) {
                const Rect r = pending.back();
                pending.pop_back();
                const double longest = std::max((r.s1 - r.s0) * side_a, (r.t1 - r.t0) * side_b);
                if (eye && longest >= 2 * kMinCell - 1e-9) {
                    const Vec3 mid = at((r.s0 + r.s1) / 2, (r.t0 + r.t1) / 2);
                    const double near = std::max(length(*eye, mid) - longest * 0.75, kMinCell);
                    if (longest > near / kCellDetail) {
                        const double sm = (r.s0 + r.s1) / 2;
                        const double tm = (r.t0 + r.t1) / 2;
                        pending.push_back({r.s0, sm, tm, r.t1});
                        pending.push_back({sm, r.s1, tm, r.t1});
                        pending.push_back({sm, r.s1, r.t0, tm});
                        pending.push_back({r.s0, sm, r.t0, tm});
                        continue;
                    }
                }
                out.push_back({corner(r.s0, r.t0), corner(r.s1, r.t0), corner(r.s1, r.t1),
                               corner(r.s0, r.t1)});
            }
        }
    return out;
}

std::vector<ViewCorner> clip_near(std::span<const ViewCorner> poly) {
    std::vector<ViewCorner> out;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const ViewCorner& a = poly[i];
        const ViewCorner& b = poly[(i + 1) % poly.size()];
        const bool a_in = a.c.z >= kNearPlane;
        const bool b_in = b.c.z >= kNearPlane;
        if (a_in) out.push_back(a);
        if (a_in != b_in) {
            const double t = (kNearPlane - a.c.z) / (b.c.z - a.c.z);
            out.push_back({{a.c.x + (b.c.x - a.c.x) * t, a.c.y + (b.c.y - a.c.y) * t, kNearPlane},
                           a.u + (b.u - a.u) * t,
                           a.v + (b.v - a.v) * t});
        }
    }
    return out;
}

double tex_fade(double distance) {
    return std::clamp((kTexFadeTo - distance) / (kTexFadeTo - kTexFadeFrom), 0.0, 1.0);
}

std::vector<ScreenCorner> clip_rect(std::span<const ScreenCorner> poly, double x1, double y1,
                                    double x2, double y2) {
    std::vector<ScreenCorner> out(poly.begin(), poly.end());
    // По одной стороне прямоугольника за проход: inside — точка с той
    // стороны, at — доля ребра a→b до стороны.
    const auto pass = [&](auto inside, auto at) {
        std::vector<ScreenCorner> next;
        for (std::size_t i = 0; i < out.size(); ++i) {
            const ScreenCorner& a = out[i];
            const ScreenCorner& b = out[(i + 1) % out.size()];
            if (inside(a)) next.push_back(a);
            if (inside(a) != inside(b)) {
                const double t = at(a, b);
                next.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.u + (b.u - a.u) * t,
                                a.v + (b.v - a.v) * t, a.a + (b.a - a.a) * t});
            }
        }
        out = std::move(next);
    };
    pass([&](const ScreenCorner& p) { return p.x >= x1; },
         [&](const ScreenCorner& a, const ScreenCorner& b) { return (x1 - a.x) / (b.x - a.x); });
    pass([&](const ScreenCorner& p) { return p.x <= x2; },
         [&](const ScreenCorner& a, const ScreenCorner& b) { return (x2 - a.x) / (b.x - a.x); });
    pass([&](const ScreenCorner& p) { return p.y >= y1; },
         [&](const ScreenCorner& a, const ScreenCorner& b) { return (y1 - a.y) / (b.y - a.y); });
    pass([&](const ScreenCorner& p) { return p.y <= y2; },
         [&](const ScreenCorner& a, const ScreenCorner& b) { return (y2 - a.y) / (b.y - a.y); });
    if (out.size() < 3) return {};
    double u0 = out.front().u;
    double v0 = out.front().v;
    for (const ScreenCorner& p : out) {
        u0 = std::min(u0, p.u);
        v0 = std::min(v0, p.v);
    }
    u0 = std::floor(u0);
    v0 = std::floor(v0);
    for (ScreenCorner& p : out) {
        p.u -= u0;
        p.v -= v0;
    }
    return out;
}

}  // namespace aim::core
