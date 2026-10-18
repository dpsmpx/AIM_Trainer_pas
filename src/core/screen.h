#pragma once

// Размеры окна и поля замера — общие для программы и её проверок (AUD-22:
// константы не дублируются).

#include <algorithm>
#include <cmath>

namespace aim::core {

/// Логическое окно меню, панелей и итога — 800×600 в масштабе (D-42, D-50).
constexpr int kWindowWidth = 800;
constexpr int kWindowHeight = 600;

/// Поле замера (D-52): всё окно в логических пикселях, не меньше 800×600.
struct Field {
    int w = kWindowWidth;
    int h = kWindowHeight;

    friend bool operator==(const Field&, const Field&) = default;
};

/// Наибольшая сторона поля в файлах: больше — испорченная строка.
inline constexpr int kMaxFieldSide = 16'384;

/// Поле окна pixels_w × pixels_h пикселей при масштабе монитора scale
/// (пикселей на логический): не меньше 800×600 и не больше kMaxFieldSide.
inline Field field_of(int pixels_w, int pixels_h, double scale) {
    if (!(scale > 0.0)) scale = 1.0;
    const auto side = [&](int pixels, int least) {
        const auto logical = static_cast<int>(std::lround(pixels / scale));
        return std::clamp(logical, least, kMaxFieldSide);
    };
    return {side(pixels_w, kWindowWidth), side(pixels_h, kWindowHeight)};
}

}  // namespace aim::core
