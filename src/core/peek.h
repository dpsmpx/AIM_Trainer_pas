#pragma once

// 3D-замер «Выглядывание из-за угла» (D-58): сцена, взгляд, противник.
//
// Мир — в метрах: x вправо, y вверх, z вперёд от игрока; игрок стоит в
// начале координат, глаза — на высоте kEyeHeight. Перед ним — стена с
// проходом посередине; за стеной противник выходит из-за левого или правого
// края прохода, стоит (или ходит по проходу) и уходит обратно. Взгляд —
// рыскание yaw (вправо — плюс) и тангаж pitch (вверх — плюс) в градусах,
// поворот — как в CS2: чувствительность × 0,022° на отсчёт мыши. Поле
// зрения — 90° по горизонтали при 4:3: шире окно — шире вид (как в CS2).
// Всё здесь — без SDL: рисует программа (app/peek_view.h).

#include <array>
#include <optional>

#include "core/random.h"
#include "core/screen.h"
#include "core/target.h"
#include "core/time.h"

namespace aim::core {

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    friend bool operator==(const Vec3&, const Vec3&) = default;
};

/// Коробка со сторонами вдоль осей.
struct Box {
    Vec3 min;
    Vec3 max;
};

/// Взгляд, градусы.
struct View {
    double yaw = 0.0;
    double pitch = 0.0;

    friend bool operator==(const View&, const View&) = default;
};

/// Поворот на отсчёт мыши при чувствительности 1, градусы — m_yaw и
/// m_pitch CS2.
inline constexpr double kDegreesPerCount = 0.022;
/// Тангаж — не дальше, чем почти вертикально.
inline constexpr double kMaxPitch = 89.0;
/// Чувствительность 3D-замера: границы, шаг и по умолчанию (D-58).
inline constexpr double kMinSensitivity = 0.1;
inline constexpr double kMaxSensitivity = 10.0;
inline constexpr double kSensitivityStep = 0.05;
inline constexpr double kDefaultSensitivity = 1.0;

/// Глаза игрока над полом, м.
inline constexpr double kEyeHeight = 1.6;
/// Тангенс половины вертикального поля зрения: 90° по горизонтали при 4:3.
inline constexpr double kHalfFovTan = 0.75;
/// Ближе этого (по оси взгляда) точки не рисуются, м.
inline constexpr double kNearPlane = 0.05;

/// Взгляд v, повёрнутый мышью на dx, dy отсчётов (dy — к себе, вниз по
/// экрану: взгляд опускается); тангаж — в ±kMaxPitch, рыскание — в
/// (−180, 180].
View turned(View v, double dx, double dy, double sensitivity);
/// Глаза игрока.
Vec3 eye();
/// Единичный вектор взгляда.
Vec3 direction(View v);
/// Взгляд из глаз на точку p.
View view_at(Vec3 p);
/// Точка мира p в системе взгляда: x вправо, y вверх, z — вдоль взгляда.
Vec3 to_view(Vec3 p, View v);
/// Точка системы взгляда c на экране поля f (центр поля — прицел); ближе
/// kNearPlane — пусто.
std::optional<Vec2> project_view(Vec3 c, Field f);
/// Точка мира p на экране поля f при взгляде v.
std::optional<Vec2> project(Vec3 p, View v, Field f);
/// Луч из origin по dir: расстояние до коробки b (dir — единичный); мимо —
/// пусто. Начало внутри коробки — 0.
std::optional<double> ray_box(Vec3 origin, Vec3 dir, const Box& b);

// ---- Сцена ----

/// Стена с проходом: левая и правая части, проход — |x| < kGapHalf.
inline constexpr double kGapHalf = 1.0;
inline constexpr double kWallNear = 5.0;  ///< передняя грань стены, м
inline constexpr double kWallFar = 6.0;   ///< задняя грань стены, м
inline constexpr double kWallHeight = 2.6;
inline constexpr double kWallHalfWidth = 12.0;
inline constexpr Box kLeftWall{{-kWallHalfWidth, 0.0, kWallNear},
                               {-kGapHalf, kWallHeight, kWallFar}};
inline constexpr Box kRightWall{{kGapHalf, 0.0, kWallNear},
                                {kWallHalfWidth, kWallHeight, kWallFar}};
/// Дальняя стена за проходом.
inline constexpr Box kBackWall{{-kWallHalfWidth, 0.0, 12.0}, {kWallHalfWidth, 4.0, 12.4}};
/// Пол — тонкая коробка под ногами до дальней стены.
inline constexpr Box kFloor{{-kWallHalfWidth, -0.1, 0.5}, {kWallHalfWidth, 0.0, 12.0}};
/// Всё, что закрывает противника и ловит промах.
inline constexpr std::array<Box, 4> kSceneBoxes{kLeftWall, kRightWall, kBackWall, kFloor};

/// Противник: тело и голова — коробки.
inline constexpr double kBodyHalfWidth = 0.25;
inline constexpr double kBodyHalfDepth = 0.15;
inline constexpr double kBodyHeight = 1.45;
inline constexpr double kHeadHalf = 0.13;
inline constexpr double kHeadTop = 1.75;
/// Глубина противника за стеной, м: от и до.
inline constexpr double kEnemyNearZ = 7.0;
inline constexpr double kEnemyFarZ = 10.0;
/// Скорость выхода из-за угла и шага по проходу, м/с.
inline constexpr double kPeekSpeed = 4.0;
inline constexpr double kStrafeSpeed = 2.5;
/// Пауза до выхода: от и до (как у замера на цвет).
inline constexpr Nanoseconds kPeekMinDelay = ms(1000);
inline constexpr Nanoseconds kPeekMaxDelay = ms(3000);

struct Enemy {
    Box body;
    Box head;
};
/// Противник с центром ног (x, 0, z).
Enemy enemy_at(double x, double z);
/// Середина головы.
Vec3 head_center(const Enemy& e);

/// Попадание лучом взгляда.
enum class PeekHit : std::uint8_t { None, Body, Head };

/// Один выход противника: из-за какого края, на какой глубине, когда.
class Peek {
public:
    /// Выход, который начнётся в start: сторона, глубина и насколько далеко
    /// выйдет — из rng; exposure — сколько стоит на виду; moving — ходит по
    /// проходу. Порядок обращений к rng: between(0, 1) — сторона; unit —
    /// глубина; unit — насколько выйдет.
    static Peek start(Nanoseconds start, Nanoseconds exposure, bool moving, Random& rng);

    /// Где противник в момент t (x центра; до выхода и после ухода — за
    /// стеной).
    [[nodiscard]] double x_at(Nanoseconds t) const;
    [[nodiscard]] double z() const { return z_; }
    [[nodiscard]] Enemy enemy_at(Nanoseconds t) const { return core::enemy_at(x_at(t), z_); }
    /// Ушёл обратно за стену: выход кончился.
    [[nodiscard]] bool gone(Nanoseconds t) const { return t >= gone_at_; }
    /// Виден ли противник в момент t при взгляде v на поле f: хоть одна его
    /// точка не закрыта стеной и попадает на экран.
    [[nodiscard]] bool visible(Nanoseconds t, View v, Field f) const;
    /// Луч взгляда v в момент t: голова, тело или мимо (стена ближе — мимо).
    [[nodiscard]] PeekHit hit(Nanoseconds t, View v) const;
    [[nodiscard]] int side() const { return side_; }

private:
    /// На виду: стоит на месте выхода или ходит по проходу.
    [[nodiscard]] double standing_x(Nanoseconds t) const;

    int side_ = 1;  // −1 — слева, +1 — справа
    double z_ = kEnemyNearZ;
    double hidden_x_ = 0.0;  // за стеной, со знаком стороны
    double out_x_ = 0.0;     // на виду, со знаком стороны
    bool moving_ = false;
    Nanoseconds start_ = 0;    // начал выходить
    Nanoseconds out_at_ = 0;   // вышел
    Nanoseconds back_at_ = 0;  // пошёл обратно
    Nanoseconds gone_at_ = 0;  // скрылся
};

}  // namespace aim::core
