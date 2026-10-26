#pragma once

// Грани 3D-сцены с координатами текстуры (D-104): грань коробки, её клетки
// и обрезка по ближней плоскости. SDL накладывает текстуру на треугольник
// без перспективы (docs/ARCHITECTURE.md, §10): большая грань в глубину
// поплыла бы — её делят на клетки, и внутри клетки искажение мало. Всё
// здесь — без SDL: рисует программа (app/peek_view.h).

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "core/peek.h"

namespace aim::core {

/// Грань коробки: углы по кругу и наружная нормаль.
struct BoxFace {
    std::array<Vec3, 4> corners;
    Vec3 normal;
};
/// Шесть граней коробки b: к игроку (−z), от него, слева, справа, верх, низ.
std::array<BoxFace, 6> box_faces(const Box& b);

/// Сдвиг координат текстуры по сцене, долей текстуры: целый, узор не
/// сдвигает, а координаты — неотрицательные (программный рендер SDL повторяет
/// отрицательные со сдвигом на тексель, §10).
inline constexpr double kTexOffset = 64.0;
/// Узор на грань целиком — от этой доли до 1 − неё: полтекселя у текстуры
/// 128 пикселей, край не берёт пиксель другого края при повторе.
inline constexpr double kTexInset = 0.5 / 128.0;

/// Точка грани в мире и координаты текстуры в долях текстуры.
struct TexCorner {
    Vec3 p;
    double u = 0.0;
    double v = 0.0;
};
using TexQuad = std::array<TexCorner, 4>;

/// Координаты текстуры точки p грани с нормалью normal коробки b: meters >
/// 0 — по сцене, повтором через meters метров (пол и верх — x и z, стены —
/// вдоль и вниз), со сдвигом kTexOffset; 0 — на грань целиком (у стены —
/// сверху вниз).
TexCorner tex_corner(Vec3 p, Vec3 normal, const Box& b, double meters);

/// Клетки у глаз мельче: сторона — не больше расстояния до клетки /
/// kCellDetail, но не меньше kMinCell метров.
inline constexpr double kCellDetail = 6.0;
inline constexpr double kMinCell = 0.25;

/// Грань f коробки b клетками не больше cell метров по каждой стороне — в
/// обходе углов грани, с координатами текстуры (tex_corner); с глазами eye
/// — клетки у них мельче (kCellDetail).
std::vector<TexQuad> face_cells(const BoxFace& f, const Box& b, double meters, double cell,
                                std::optional<Vec3> eye = std::nullopt);

/// Точка в системе взгляда с координатами текстуры.
struct ViewCorner {
    Vec3 c;
    double u = 0.0;
    double v = 0.0;
};

/// Узор вдали угасает до цвета роли (D-104): без mip-уровней тонкие линии
/// издали искрят. От kTexFadeFrom до kTexFadeTo метров от глаз —
/// непрозрачность узора от 1 до 0.
inline constexpr double kTexFadeFrom = 12.0;
inline constexpr double kTexFadeTo = 28.0;
double tex_fade(double distance);
/// Многоугольник в системе взгляда, обрезанный по ближней плоскости
/// (Сазерленд — Ходжмен по одной плоскости); координаты текстуры новых
/// вершин — линейно вдоль ребра, как и сама точка.
std::vector<ViewCorner> clip_near(std::span<const ViewCorner> poly);

/// Точка окна с координатами текстуры и непрозрачностью узора.
struct ScreenCorner {
    double x = 0.0;
    double y = 0.0;
    double u = 0.0;
    double v = 0.0;
    double a = 1.0;
};
/// Многоугольник окна, обрезанный по прямоугольнику [x1, x2] × [y1, y2];
/// координаты текстуры и непрозрачность — линейно вдоль ребра (так их и ведёт SDL по
/// треугольнику), и сдвинуты на целое к нулю: узор повторяется, а
/// программный рендер SDL отбрасывает треугольник, где координата текстуры
/// на площадь не помещается в int (§10).
std::vector<ScreenCorner> clip_rect(std::span<const ScreenCorner> poly, double x1, double y1,
                                    double x2, double y2);

}  // namespace aim::core
