#pragma once

// Узоры 3D-сцен (D-104): программа рисует их сама при запуске — без
// файлов и чужих картинок. Три набора — «Полигон», «Неон», «Минимализм» —
// и «Без текстур» (плоские грани, как прежде). Цвета — из роли темы:
// узор светлее и темнее её цвета, своя тема меняет и узоры. Противник —
// схематично: контур, полосы снаряжения, визор на голове. Всё здесь — без
// SDL: текстуры из картинок делает программа (app/peek_view.h).

#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "core/palette.h"

namespace aim::core {

/// Набор узоров 3D (D-104); по умолчанию — «Полигон».
enum class TextureSet : std::uint8_t { Polygon, Neon, Minimal, None };
inline constexpr int kTextureSetCount = 4;

/// Слово набора в профиле: polygon, neon, minimal, none.
std::string_view texture_set_word(TextureSet s);
std::optional<TextureSet> parse_texture_set(std::string_view word);
/// Название набора для игрока (строка перевода).
std::string_view texture_set_name(TextureSet s);
/// Следующий набор по кругу — строка настроек.
TextureSet next_texture_set(TextureSet s);

/// Поверхность сцены: пол, стена (проход, фасад), дальние стены (края),
/// ящик, тело и голова противника.
enum class Surface : std::uint8_t { Floor, Wall, Far, Crate, Body, Head };
inline constexpr int kSurfaceCount = 6;

/// Картинка: пиксели по строкам сверху вниз.
struct Pixmap {
    int w = 0;
    int h = 0;
    std::vector<Rgba> pixels;

    [[nodiscard]] Rgba at(int x, int y) const {
        return pixels.at(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) +
                         static_cast<std::size_t>(x));
    }
};

/// Узор поверхности surface набора set в цветах base (цвет роли темы):
/// стороны — степень двойки (повтор текстуры, docs/ARCHITECTURE.md, §10),
/// все пиксели непрозрачны; у «Без текстур» — пусто. Одни и те же входы —
/// одна и та же картинка.
Pixmap make_texture(TextureSet set, Surface surface, Rgba base);

/// Сколько метров сцены укладывается в текстуру по каждой стороне: пол,
/// стены и края — повтором по координатам сцены; 0 — на грань целиком
/// (ящик и противник: у каждой грани — свой узор целиком).
double texture_meters(Surface surface);

}  // namespace aim::core
