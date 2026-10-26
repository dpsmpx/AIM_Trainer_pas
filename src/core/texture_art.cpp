#include "core/texture_art.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <numbers>

namespace aim::core {

namespace {

// Стороны текстур — степени двойки: у части драйверов повтор текстуры
// иной стороны молча заменяется обрезкой (§10).
constexpr int kSmall = 128;
constexpr int kLarge = 256;
// Плита пола — 2 м, текстура пола — 4 × 4 плиты (8 м, kLarge пикселей).
constexpr int kTile = 64;

Rgba mix(Rgba a, Rgba b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    const auto m = [&](std::uint8_t x, std::uint8_t y) {
        return static_cast<std::uint8_t>(std::lround(x + (y - x) * t));
    };
    return {m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), 255};
}

Rgba lighter(Rgba c, double k) {
    return mix(c, {255, 255, 255, 255}, k);
}

Rgba darker(Rgba c, double k) {
    return mix(c, {0, 0, 0, 255}, k);
}

// Расстояние от середины пикселя p до ближайшей границы клеток шага step,
// пиксели: граница — между пикселями step − 1 и 0, линия симметрична и на
// стыке повтора не рвётся.
double to_line(int p, int step) {
    const double m = std::fmod(p + 0.5, static_cast<double>(step));
    return std::min(m, step - m);
}

// Свечение линии на расстоянии d: 1 — на линии, к radius — гаснет.
double glow(double d, double radius) {
    const double k = std::max(0.0, 1.0 - d / radius);
    return k * k;
}

// Шум со значениями в узлах решётки шага cell, по кругу размера size
// (повторяется без шва), сглаженный между узлами; 0…1.
double hash01(int x, int y) {
    auto h =
        static_cast<std::uint32_t>(x) * 374761393U + static_cast<std::uint32_t>(y) * 668265263U;
    h = (h ^ (h >> 13U)) * 1274126177U;
    h ^= h >> 16U;
    return static_cast<double>(h) / 4294967296.0;
}

double noise(int x, int y, int cell, int size) {
    const int cells = size / cell;
    const double fx = (x + 0.5) / cell - 0.5;
    const double fy = (y + 0.5) / cell - 0.5;
    const int x0 = static_cast<int>(std::floor(fx));
    const int y0 = static_cast<int>(std::floor(fy));
    const double tx = fx - x0;
    const double ty = fy - y0;
    const auto at = [&](int ix, int iy) {
        return hash01(((ix % cells) + cells) % cells, ((iy % cells) + cells) % cells);
    };
    const double top = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * tx;
    const double bottom = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * tx;
    return top + (bottom - top) * ty;
}

// Цифры 3 × 5 точек для номеров секторов пола: строки сверху, бит 2 — левая
// точка.
constexpr std::array<std::array<std::uint8_t, 5>, 10> kDigits{{
    {7, 5, 5, 5, 7},
    {2, 6, 2, 2, 7},
    {7, 1, 7, 4, 7},
    {7, 1, 7, 1, 7},
    {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7},
    {7, 4, 7, 5, 7},
    {7, 1, 1, 1, 1},
    {7, 5, 7, 5, 7},
    {7, 5, 7, 1, 7},
}};

// Номер сектора плиты в её левом верхнем углу: две цифры, точка — 2 × 2
// пикселя.
bool sector_mark(int x, int y) {
    const int tx = x / kTile;
    const int ty = y / kTile;
    const int number = ty * (kLarge / kTile) + tx + 1;
    const int lx = x % kTile - 6;
    const int ly = y % kTile - 6;
    if (ly < 0 || ly >= 10 || lx < 0 || lx >= 14) return false;
    const int digit = lx < 6 ? number / 10 : number % 10;
    const int cx = (lx < 6 ? lx : lx - 8) / 2;
    if (lx >= 6 && lx < 8) return false;
    const std::uint8_t row =
        kDigits.at(static_cast<std::size_t>(digit)).at(static_cast<std::size_t>(ly / 2));
    return ((row >> static_cast<unsigned>(2 - cx)) & 1U) != 0;
}

Pixmap paint(int size, const std::function<Rgba(int, int)>& pixel) {
    Pixmap p{.w = size, .h = size, .pixels = {}};
    p.pixels.reserve(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            p.pixels.push_back(pixel(x, y));
    return p;
}

// Расстояние до ближайшего края грани, пиксели (ящик, противник).
int to_edge(int x, int y, int size) {
    return std::min({x, y, size - 1 - x, size - 1 - y});
}

// ---- «Полигон»: плиты с разметкой, панели с полосой, ящики со скобами ----

Pixmap polygon(Surface s, Rgba base) {
    switch (s) {
        case Surface::Floor:
            return paint(kLarge, [&](int x, int y) {
                if (std::min(to_line(x, kTile), to_line(y, kTile)) < 1.0)
                    return lighter(base, 0.22);
                if (sector_mark(x, y)) return lighter(base, 0.3);
                if (std::min(to_line(x, 16), to_line(y, 16)) < 1.0) return lighter(base, 0.07);
                return base;
            });
        case Surface::Wall:
            return paint(kSmall, [&](int x, int y) {
                if (to_line(x, kTile) < 1.0 || to_line(y, kSmall) < 1.0) return darker(base, 0.25);
                if (y >= 88 && y < 96) return lighter(base, 0.15);
                if (y == 87 || y == 96) return darker(base, 0.12);
                return base;
            });
        case Surface::Far:
            return paint(kSmall, [&](int x, int y) {
                if (to_line(x, kSmall) < 1.0) return darker(base, 0.18);
                if (to_line(y, 32) < 1.0) return darker(base, 0.06);
                return base;
            });
        case Surface::Crate:
            return paint(kSmall, [&](int x, int y) {
                if (to_edge(x, y, kSmall) < 4) return darker(base, 0.2);
                const int u = std::min(x, kSmall - 1 - x);
                const int v = std::min(y, kSmall - 1 - y);
                const bool arm_u = u >= 8 && u < 12 && v >= 8 && v < 32;
                const bool arm_v = v >= 8 && v < 12 && u >= 8 && u < 32;
                if (arm_u || arm_v) return lighter(base, 0.25);
                if (u == 40 || v == 40) return darker(base, 0.08);
                return base;
            });
        case Surface::Body:
        case Surface::Head: break;
    }
    return {};
}

// ---- «Неон»: тёмные поверхности, светящиеся швы и линии ----

Pixmap neon(Surface s, Rgba base) {
    const Rgba dark = darker(base, 0.62);
    const Rgba light = lighter(base, 0.65);
    const auto lit = [&](double d, double radius) { return mix(dark, light, glow(d, radius)); };
    switch (s) {
        case Surface::Floor:
            return paint(kLarge, [&](int x, int y) {
                return lit(std::min(to_line(x, kTile), to_line(y, kTile)), 4.0);
            });
        case Surface::Wall:
            return paint(kSmall, [&](int x, int y) {
                return lit(std::min(to_line(x, kTile), std::abs(y + 0.5 - 92.0)), 3.5);
            });
        case Surface::Far:
            return paint(kSmall, [&](int /*x*/, int y) {
                return mix(dark, light, 0.5 * glow(to_line(y, 32), 2.5));
            });
        case Surface::Crate:
            return paint(kSmall, [&](int x, int y) {
                const double edge = to_edge(x, y, kSmall) + 0.5;
                const double cross =
                    std::min(std::abs(x - y), std::abs(x + y - (kSmall - 1))) / std::numbers::sqrt2;
                return lit(std::min(edge - 3.0 > 0 ? edge - 3.0 : 0.0, cross + 1.5), 4.0);
            });
        case Surface::Body:
        case Surface::Head: break;
    }
    return {};
}

// ---- «Минимализм»: едва заметная фактура и тонкие швы ----

Pixmap minimal(Surface s, Rgba base) {
    const auto grain = [&](int x, int y, int size) {
        const double n = noise(x, y, 16, size) - 0.5;
        return n > 0 ? lighter(base, n * 0.08) : darker(base, -n * 0.08);
    };
    switch (s) {
        case Surface::Floor:
            return paint(kLarge, [&](int x, int y) {
                if (std::min(to_line(x, kTile), to_line(y, kTile)) < 1.0) return darker(base, 0.08);
                return grain(x, y, kLarge);
            });
        case Surface::Wall:
            return paint(kSmall, [&](int x, int y) {
                if (to_line(x, kTile) < 1.0 || to_line(y, kSmall) < 1.0) return darker(base, 0.08);
                return grain(x, y, kSmall);
            });
        case Surface::Far:
            return paint(kSmall, [&](int x, int y) {
                if (to_line(x, kSmall) < 1.0) return darker(base, 0.06);
                return grain(x, y, kSmall);
            });
        case Surface::Crate:
            return paint(kSmall, [&](int x, int y) {
                if (to_edge(x, y, kSmall) < 2) return darker(base, 0.1);
                return grain(x, y, kSmall);
            });
        case Surface::Body:
        case Surface::Head: break;
    }
    return {};
}

// ---- Противник: схематично, во всех наборах — силуэт и цвет роли ----

Pixmap enemy(TextureSet set, Surface s, Rgba base) {
    // Контур: у «Неона» — светлый, у «Минимализма» — тоньше.
    const int outline = set == TextureSet::Minimal ? 2 : 3;
    const Rgba edge = set == TextureSet::Neon ? lighter(base, 0.5) : darker(base, 0.35);
    if (s == Surface::Head) {
        // Визор — тёмная полоса посередине, у «Неона» — светится.
        return paint(kSmall, [&](int x, int y) {
            if (to_edge(x, y, kSmall) < outline) return edge;
            if (y >= 40 && y < 72) {
                if (set == TextureSet::Neon) return lighter(base, 0.6);
                if (set == TextureSet::Polygon && y < 44) return lighter(base, 0.3);
                return darker(base, set == TextureSet::Minimal ? 0.4 : 0.55);
            }
            return base;
        });
    }
    // Тело: пояс, плечевая полоса и разгрузка посередине груди.
    return paint(kSmall, [&](int x, int y) {
        if (to_edge(x, y, kSmall) < outline) return edge;
        if (y >= 66 && y < 74) return darker(base, 0.3);
        if (set == TextureSet::Minimal) return base;
        if (y >= 14 && y < 20) return darker(base, 0.2);
        if (y >= 20 && y < 66 && x >= 58 && x < 70) return darker(base, 0.15);
        return base;
    });
}

}  // namespace

std::string_view texture_set_word(TextureSet s) {
    switch (s) {
        case TextureSet::Neon: return "neon";
        case TextureSet::Minimal: return "minimal";
        case TextureSet::None: return "none";
        case TextureSet::Polygon: break;
    }
    return "polygon";
}

std::optional<TextureSet> parse_texture_set(std::string_view word) {
    for (const TextureSet s :
         {TextureSet::Polygon, TextureSet::Neon, TextureSet::Minimal, TextureSet::None})
        if (texture_set_word(s) == word) return s;
    return std::nullopt;
}

std::string_view texture_set_name(TextureSet s) {
    switch (s) {
        case TextureSet::Neon: return "Неон";
        case TextureSet::Minimal: return "Минимализм";
        case TextureSet::None: return "Без текстур";
        case TextureSet::Polygon: break;
    }
    return "Полигон";
}

TextureSet next_texture_set(TextureSet s) {
    return static_cast<TextureSet>((static_cast<int>(s) + 1) % kTextureSetCount);
}

Pixmap make_texture(TextureSet set, Surface surface, Rgba base) {
    base.a = 255;
    if (set == TextureSet::None) return {};
    if (surface == Surface::Body || surface == Surface::Head) return enemy(set, surface, base);
    switch (set) {
        case TextureSet::Neon: return neon(surface, base);
        case TextureSet::Minimal: return minimal(surface, base);
        case TextureSet::Polygon:
        case TextureSet::None: break;
    }
    return polygon(surface, base);
}

double texture_meters(Surface surface) {
    switch (surface) {
        case Surface::Floor: return 8.0;
        case Surface::Wall:
        case Surface::Far: return 4.0;
        case Surface::Crate:
        case Surface::Body:
        case Surface::Head: break;
    }
    return 0.0;
}

}  // namespace aim::core
