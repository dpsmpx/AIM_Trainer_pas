// Узоры 3D-сцен (D-104): наборы разные и повторяются от запуска к запуску,
// стороны — степени двойки, цвета — от роли темы, повтор без шва.

#include "core/texture_art.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>

namespace aim::core {
namespace {

constexpr std::array<TextureSet, 3> kSets{TextureSet::Polygon, TextureSet::Neon,
                                          TextureSet::Minimal};
constexpr std::array<Surface, kSurfaceCount> kSurfaces{
    Surface::Floor, Surface::Wall, Surface::Far, Surface::Crate, Surface::Body, Surface::Head};
constexpr Rgba kBase{120, 110, 95, 255};

int diff(Rgba a, Rgba b) {
    return std::abs(a.r - b.r) + std::abs(a.g - b.g) + std::abs(a.b - b.b);
}

double brightness(const Pixmap& p) {
    double sum = 0.0;
    for (const Rgba c : p.pixels)
        sum += c.r + c.g + c.b;
    return sum / static_cast<double>(p.pixels.size());
}

TEST(TextureArt, WordsNamesAndCycle) {
    TextureSet s = TextureSet::Polygon;
    for (int i = 0; i < kTextureSetCount; ++i) {
        EXPECT_EQ(parse_texture_set(texture_set_word(s)), s);
        EXPECT_FALSE(texture_set_name(s).empty());
        s = next_texture_set(s);
    }
    EXPECT_EQ(s, TextureSet::Polygon) << "по кругу из четырёх";
    EXPECT_EQ(next_texture_set(TextureSet::Minimal), TextureSet::None);
    EXPECT_FALSE(parse_texture_set("marble"));
}

TEST(TextureArt, EverySetAndSurfaceIsAnOpaquePowerOfTwoAndRepeats) {
    for (const TextureSet set : kSets)
        for (const Surface s : kSurfaces) {
            const Pixmap p = make_texture(set, s, kBase);
            ASSERT_GT(p.w, 0);
            EXPECT_EQ(p.w & (p.w - 1), 0) << "степень двойки";
            EXPECT_EQ(p.h & (p.h - 1), 0);
            EXPECT_EQ(p.pixels.size(), static_cast<std::size_t>(p.w * p.h));
            EXPECT_TRUE(std::ranges::all_of(p.pixels, [](Rgba c) { return c.a == 255; }));
            EXPECT_EQ(make_texture(set, s, kBase).pixels, p.pixels) << "одни входы — одна картинка";
        }
    EXPECT_TRUE(make_texture(TextureSet::None, Surface::Floor, kBase).pixels.empty());
}

TEST(TextureArt, SetsDifferAndFollowTheThemeColor) {
    for (const Surface s : kSurfaces) {
        const Pixmap polygon = make_texture(TextureSet::Polygon, s, kBase);
        const Pixmap neon = make_texture(TextureSet::Neon, s, kBase);
        const Pixmap minimal = make_texture(TextureSet::Minimal, s, kBase);
        EXPECT_NE(polygon.pixels, neon.pixels);
        EXPECT_NE(polygon.pixels, minimal.pixels);
        EXPECT_NE(neon.pixels, minimal.pixels);
        EXPECT_NE(make_texture(TextureSet::Polygon, s, {40, 80, 160, 255}).pixels, polygon.pixels)
            << "своя тема — свои узоры";
        // Сцена: «Полигон» и «Минимализм» — около цвета роли, «Неон» — темнее
        // (у противника визор и пояс темнее законно).
        if (s == Surface::Body || s == Surface::Head) continue;
        const double base = kBase.r + kBase.g + kBase.b;
        EXPECT_NEAR(brightness(minimal), base, base * 0.1);
        EXPECT_NEAR(brightness(polygon), base, base * 0.2);
        EXPECT_LT(brightness(neon), base * 0.8);
    }
}

TEST(TextureArt, TiledSurfacesRepeatWithoutASeam) {
    // Пол, стены и края повторяются по сцене: на стыке повтора перепад не
    // больше, чем между соседними столбцами и строками внутри (и шага
    // округления).
    for (const TextureSet set : kSets)
        for (const Surface s : {Surface::Floor, Surface::Wall, Surface::Far}) {
            EXPECT_GT(texture_meters(s), 0.0);
            const Pixmap p = make_texture(set, s, kBase);
            for (int y = 0; y < p.h; ++y) {
                int inside = 0;
                for (int x = 1; x < p.w; ++x)
                    inside = std::max(inside, diff(p.at(x - 1, y), p.at(x, y)));
                EXPECT_LE(diff(p.at(p.w - 1, y), p.at(0, y)), inside + 2) << "строка " << y;
            }
            for (int x = 0; x < p.w; ++x) {
                int inside = 0;
                for (int y = 1; y < p.h; ++y)
                    inside = std::max(inside, diff(p.at(x, y - 1), p.at(x, y)));
                EXPECT_LE(diff(p.at(x, p.h - 1), p.at(x, 0)), inside + 2) << "столбец " << x;
            }
        }
    EXPECT_DOUBLE_EQ(texture_meters(Surface::Crate), 0.0) << "ящик — узор на грань целиком";
}

TEST(TextureArt, EnemyIsSchematicOutlineAndVisor) {
    // Противник — цвет роли с контуром; на голове — визор: середина темнее
    // (у «Неона» — светится); на теле — пояс.
    for (const TextureSet set : kSets) {
        const Pixmap head = make_texture(set, Surface::Head, kBase);
        const Pixmap body = make_texture(set, Surface::Body, kBase);
        EXPECT_EQ(head.at(head.w / 2, 20), kBase) << "лицо — цвет роли";
        EXPECT_NE(head.at(head.w / 2, head.h / 2), kBase) << "визор";
        EXPECT_NE(head.at(0, 20), kBase) << "контур";
        EXPECT_EQ(body.at(30, 40), kBase);
        EXPECT_NE(body.at(30, 70), kBase) << "пояс";
    }
    EXPECT_LT(diff(make_texture(TextureSet::Polygon, Surface::Head, kBase).at(64, 60), {0, 0, 0}),
              diff(kBase, {0, 0, 0}))
        << "у «Полигона» визор темнее";
}

}  // namespace
}  // namespace aim::core
