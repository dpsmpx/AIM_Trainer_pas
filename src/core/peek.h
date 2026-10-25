#pragma once

// 3D-замер (D-58, D-60, D-61): сцены, взгляд, ходьба, противник.
//
// Мир — в метрах: x вправо, y вверх, z вперёд от начала замера; игрок
// стоит на полу в точке Spot, глаза — на высоте Spot::eye (стоя —
// kEyeHeight, ниже в приседе и выше в прыжке, D-68). Сцены: стена с
// проходом (выглядывание из-за угла), площадка с ящиками на разной
// дальности, стена с двумя проходами (D-66) и круг ящиков вокруг игрока
// (D-103). Противник выходит из-за края прохода или ящика, стоит (или
// ходит) и уходит обратно; до выхода и после ухода его нет. Взгляд —
// рыскание yaw (вправо — плюс) и тангаж pitch (вверх — плюс) в градусах,
// поворот — как в CS2: чувствительность × 0,022° на отсчёт мыши. Поле
// зрения — 90° по горизонтали при 4:3: шире окно — шире вид (как в CS2).
// Ходьба — WASD относительно взгляда, сквозь стены и ящики нельзя; Ctrl —
// присед, Space — прыжок, числа — CS2 (D-68). Всё здесь — без SDL: рисует
// программа (app/peek_view.h).

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/measure.h"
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

/// Глаза стоящего игрока над полом, м. Это 64 единицы CS2 — отсюда перевод
/// единиц CS2 в метры (kCs2Unit, D-68).
inline constexpr double kEyeHeight = 1.6;
inline constexpr double kCs2Unit = kEyeHeight / 64.0;

/// Где стоит игрок: точка пола (x, z) и глаза над полом.
struct Spot {
    double x = 0.0;
    double z = 0.0;
    double eye = kEyeHeight;  ///< ниже в приседе, выше в прыжке (D-68)

    friend bool operator==(const Spot&, const Spot&) = default;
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

/// Тангенс половины вертикального поля зрения: 90° по горизонтали при 4:3.
inline constexpr double kHalfFovTan = 0.75;
/// Ближе этого (по оси взгляда) точки не рисуются, м.
inline constexpr double kNearPlane = 0.05;

/// Взгляд v, повёрнутый мышью на dx, dy отсчётов (dy — к себе, вниз по
/// экрану: взгляд опускается); тангаж — в ±kMaxPitch, рыскание — в
/// (−180, 180].
View turned(View v, double dx, double dy, double sensitivity);
/// Глаза игрока в at.
Vec3 eye(Spot at = {});
/// Единичный вектор взгляда.
Vec3 direction(View v);
/// Взгляд из глаз игрока в at на точку p.
View view_at(Vec3 p, Spot at = {});
/// Точка мира p в системе взгляда игрока в at: x вправо, y вверх, z — вдоль
/// взгляда.
Vec3 to_view(Vec3 p, View v, Spot at = {});
/// Точка системы взгляда c на экране поля f (центр поля — прицел); ближе
/// kNearPlane — пусто.
std::optional<Vec2> project_view(Vec3 c, Field f);
/// Точка мира p на экране поля f при взгляде v игрока в at.
std::optional<Vec2> project(Vec3 p, View v, Field f, Spot at = {});
/// Угол от взгляда v игрока в at до точки p, градусы: 0 — прицел точно на
/// ней (префайр, D-67).
double angle_to(View v, Vec3 p, Spot at = {});
/// Ближайшая к p точка коробки b.
Vec3 nearest_on(const Box& b, Vec3 p);
/// Луч из origin по dir: расстояние до коробки b (dir — единичный); мимо —
/// пусто. Начало внутри коробки — 0.
std::optional<double> ray_box(Vec3 origin, Vec3 dir, const Box& b);

// ---- Сцены ----

/// Сцена: пол (рисуется первым), края (стены вокруг и что всегда за
/// препятствиями — перекрытия здания, D-103; сразу после пола) и
/// препятствия (стена с проходом, ящики, фасад). Края и препятствия
/// закрывают обзор, ловят выстрел и не пускают игрока.
struct Scene {
    Box floor;
    std::vector<Box> bounds;
    std::vector<Box> obstacles;
};
/// Сцена сцены-опции a.
const Scene& scene_of(Arena a);

/// Проход: стена на глубине kWallNear…kWallFar, проход — |x| < kGapHalf.
/// Два прохода (D-66) — в той же стене, серединами на ±kDoorsOffset.
inline constexpr double kGapHalf = 1.0;
inline constexpr double kDoorsOffset = 3.0;
inline constexpr double kWallNear = 5.0;
inline constexpr double kWallFar = 6.0;
inline constexpr double kWallHeight = 2.6;
inline constexpr double kWallHalfWidth = 12.0;
/// Глубина противника за стеной прохода, м: от и до.
inline constexpr double kEnemyNearZ = 7.0;
inline constexpr double kEnemyFarZ = 10.0;

/// Площадка: ящик 2 × 2 м в плане 2 × 1 м, противник прячется за ним — в
/// его тени из начала замера.
struct Crate {
    double x = 0.0;
    double z = 0.0;  ///< середина ящика, м от начала замера
};
inline constexpr double kCrateHalfWidth = 1.0;
inline constexpr double kCrateHalfDepth = 0.5;
inline constexpr double kCrateHeight = 2.0;
/// Ящики площадки — от ближних к дальним, по четыре на дальность.
/// Раскладка — чтобы из начала замера у каждого ящика хоть одна сторона
/// выхода была на виду (Peek::fair_from).
inline constexpr std::array<Crate, 12> kCrates{{
    {-9.0, 7.0},
    {10.0, 9.0},
    {-5.0, 12.0},
    {-4.0, 14.0},
    {8.0, 17.0},
    {2.0, 20.0},
    {8.0, 24.0},
    {-4.0, 27.0},
    {-5.0, 33.0},
    {8.0, 38.0},
    {0.0, 43.0},
    {-3.0, 48.0},
}};
/// Дальности площадки (D-61): от начала замера до противника, м — близко
/// от kNearFrom до kMidFrom, средне — до kFarFrom, далеко — до kFarTo.
inline constexpr double kNearFrom = 5.0;
inline constexpr double kMidFrom = 15.0;
inline constexpr double kFarFrom = 30.0;
inline constexpr double kFarTo = 50.0;
/// Ящики дальности r — по глубине противника за ними (enemy_depth): первый
/// и за последним в kCrates.
struct CrateSpan {
    int first = 0;
    int end = 0;
};
CrateSpan crates_of(Range r);

/// Круг (D-103): восемь ящиков 2 × 2 м вокруг начала замера на 10–12 м,
/// через 45°; противник прячется за ящиком от середины круга и выходит
/// вбок. Края — стены в kRingHalf от середины.
inline constexpr std::array<Crate, 8> kRingCrates{{
    {0.0, 10.0},
    {8.5, 8.5},
    {10.0, 0.0},
    {8.5, -8.5},
    {0.0, -10.0},
    {-8.5, -8.5},
    {-10.0, 0.0},
    {-8.5, 8.5},
}};
inline constexpr double kRingHalf = 18.0;
/// Ящик круга — квадрат: с любой стороны одинаковый.
inline constexpr double kPillarHalf = 1.0;
/// Выход — из-за ящика, который в начале паузы не ближе этого угла к
/// взгляду, градусы: вне поля зрения (90° по горизонтали).
inline constexpr double kFlankMinAngle = 60.0;

/// Здание (D-103): фасад от kFacadeNear до kFacadeFar перед игроком, шириной
/// 2 × kFacadeHalf, в kFloors этажей по kFloorHeight; на каждом этаже три
/// окна — серединами на 0 и ±kWindowSpacing, полушириной kWindowHalf, от
/// kSillHeight до kLintelHeight над полом этажа. За фасадом — комнаты до
/// kFacadeBack с перекрытиями толщиной kSlabThickness; противник — на полу
/// своего этажа, в комнате за окном.
inline constexpr double kFacadeNear = 12.0;
inline constexpr double kFacadeFar = 12.4;
inline constexpr double kFacadeBack = 16.4;
inline constexpr double kFacadeHalf = 10.0;
inline constexpr int kFloors = 3;
inline constexpr double kFloorHeight = 3.0;
inline constexpr double kWindowSpacing = 5.0;
inline constexpr double kWindowHalf = 1.0;
inline constexpr double kSillHeight = 0.7;
inline constexpr double kLintelHeight = 2.5;
inline constexpr double kSlabThickness = 0.2;

// ---- Ходьба (D-60) ----

/// Клавиши хода — биты.
inline constexpr std::uint8_t kWalkForward = 1;
inline constexpr std::uint8_t kWalkBack = 2;
inline constexpr std::uint8_t kWalkLeft = 4;
inline constexpr std::uint8_t kWalkRight = 8;
/// Скорость ходьбы, м/с; по диагонали — та же.
inline constexpr double kWalkSpeed = 5.0;
/// Игрок в плане — круг этого радиуса, м.
inline constexpr double kPlayerRadius = 0.3;

/// Игрок из at через dt с клавишами keys при рыскании yaw: вперёд — по
/// взгляду на полу, со скоростью speed; сквозь края и препятствия сцены
/// нельзя (на любой высоте), вдоль них — скользит.
Spot walked(Spot at, std::uint8_t keys, double yaw, Nanoseconds dt, const Scene& s,
            double speed = kWalkSpeed);

// ---- Присед и прыжок (D-68) ----

/// Клавиши приседа и прыжка — биты рядом с клавишами хода; kWalkMoves —
/// все клавиши хода (реплеи до версии 6), kWalkKeys — все.
inline constexpr std::uint8_t kWalkCrouch = 16;
inline constexpr std::uint8_t kWalkJump = 32;
inline constexpr std::uint8_t kWalkMoves = 15;
inline constexpr std::uint8_t kWalkKeys = 63;
/// Присед: глаза ниже на 18 единиц CS2 (46 против 64), опускаются и
/// поднимаются за kCrouchTime; шаг — доля kCrouchSpeedShare обычного (CS2:
/// 85 из 250 единиц/с).
inline constexpr double kCrouchDrop = 18.0 * kCs2Unit;
inline constexpr Nanoseconds kCrouchTime = ms(200);
inline constexpr double kCrouchSpeedShare = 0.34;
/// Прыжок: скорость вверх и тяжесть — sv_jump_impulse и sv_gravity CS2 в
/// метрах программы.
inline constexpr double kJumpSpeed = 301.99338 * kCs2Unit;
inline constexpr double kGravity = 800.0 * kCs2Unit;

/// Тело игрока по высоте.
struct Stance {
    double crouch = 0.0;  ///< 0 — стоит, 1 — присел
    double lift = 0.0;    ///< ноги над полом, м
    double rise = 0.0;    ///< скорость вверх, м/с
    bool jump_held = false;  ///< прыжок был нажат: новый — после отпускания

    friend bool operator==(const Stance&, const Stance&) = default;
};
/// Тело из s через dt с клавишами keys: присед — к нажатому или
/// отпущенному, прыжок — по нажатию на полу, в воздухе — по баллистике.
Stance stepped(Stance s, std::uint8_t keys, Nanoseconds dt);
/// Глаза над полом у тела s, м.
double eye_height(const Stance& s);
/// Скорость шага у тела s, м/с: в приседе — медленнее.
double walk_speed(const Stance& s);
/// Тело в воздухе.
constexpr bool airborne(const Stance& s) {
    return s.lift > 0.0 || s.rise > 0.0;
}

// ---- Противник ----

inline constexpr double kBodyHalfWidth = 0.25;
inline constexpr double kBodyHalfDepth = 0.15;
inline constexpr double kBodyHeight = 1.45;
inline constexpr double kHeadHalf = 0.13;
inline constexpr double kHeadTop = 1.75;
/// Скорость выхода из-за края и шага на виду, м/с.
inline constexpr double kPeekSpeed = 4.0;
inline constexpr double kStrafeSpeed = 2.5;
/// Перебежка (D-66): скорость противника — шаг, бег с винтовкой и с ножом
/// в CS2, м/с; на виду он — не меньше доли kDashSeenShare пути с места
/// игрока, иначе перебежка не честна.
inline constexpr double kDashWalkSpeed = 3.0;
inline constexpr double kDashRunSpeed = 5.5;
inline constexpr double kDashKnifeSpeed = 6.4;
inline constexpr double kDashSeenShare = 0.3;
double dash_speed(Dash d);
/// Стрейф (D-103): скорость шагом и бегом, м/с; направление меняется через
/// kStrafeMinTurn…kStrafeMaxTurn; бегает не дальше kStrafeSpan от места
/// выхода (от края укрытия наружу) — у края разворачивается сам.
inline constexpr double kStrafeWalkSpeed = 2.5;
inline constexpr double kStrafeRunSpeed = 5.0;
inline constexpr Nanoseconds kStrafeMinTurn = ms(300);
inline constexpr Nanoseconds kStrafeMaxTurn = ms(1000);
inline constexpr double kStrafeSpan = 3.0;
/// Мера стрейфа: заход засчитан с долей удержания не ниже kStrafeHoldPass;
/// возврат после разворота считается, если прицел сорвался с противника не
/// позже kStrafeSlip после него.
inline constexpr double kStrafeHoldPass = 0.5;
inline constexpr Nanoseconds kStrafeSlip = ms(300);
double strafe_speed(Strafe s);
/// Тень признака (D-86) на полу: от угла укрытия наружу и перед ним, м;
/// высота — чуть над полом.
inline constexpr double kShadowOut = 0.7;
inline constexpr double kShadowFront = 1.0;
inline constexpr double kShadowHeight = 0.02;

/// Глубина противника за ящиком c, м: прямо за ним, с зазором.
constexpr double enemy_depth(const Crate& c) {
    return c.z + kCrateHalfDepth + kBodyHalfDepth + 0.15;
}

struct Enemy {
    Box body;
    Box head;
};
/// Противник с центром ног (x, ground, z): ground — пол его этажа (D-103).
Enemy enemy_at(double x, double z, double ground = 0.0);
/// Середина головы.
Vec3 head_center(const Enemy& e);

/// Попадание лучом взгляда.
enum class PeekHit : std::uint8_t { None, Body, Head };
/// Выстрел, задевший противника: куда и как далеко от глаз, м.
struct PeekShot {
    PeekHit where = PeekHit::None;
    double distance = 0.0;
};

/// Один выход противника: откуда, куда, когда.
class Peek {
public:
    /// Выход в сцене arena (на площадке — в дальности range), который
    /// начнётся в start: exposure — сколько стоит на виду; moving — ходит на
    /// виду туда и обратно. Укрытие и выход — с места игрока from: прячется
    /// в тени укрытия, выходит из неё целиком (игрок за укрытием или вровень
    /// с ним — от начала замера); в краевую стену не заходит. Порядок
    /// обращений к rng — проход: between(0, 1) — сторона; unit — глубина;
    /// unit — насколько выйдет. Два прохода: between(0, 1) — сторона;
    /// between(0, 1) — проход; дальше — как у прохода. Площадка: between(0,
    /// 1) — сторона; between — ящик дальности; unit — насколько выйдет.
    /// Круг (D-103): ящик — из тех, что не ближе kFlankMinAngle к взгляду
    /// yaw с места игрока; прячется за ним от середины круга и выходит
    /// поперёк луча от неё; обращения к rng — как у площадки. Здание
    /// (D-103): between(0, 1) — сторона; between(0, kFloors − 1) — этаж;
    /// between(0, 2) — окно; дальше — как у прохода, у края окна.
    static Peek start(Arena arena, Range range, Nanoseconds start, Nanoseconds exposure,
                      bool moving, Random& rng, Spot from = {}, double yaw = 0.0);
    /// Перебежка на площадке (D-66), которая начнётся в start: из тени
    /// ящика дальности range — в тень другого ящика той же дальности, не
    /// останавливаясь, со скоростью speed; тень — с места игрока from, как
    /// у выхода. Порядок обращений к rng: between — ящик начала; between —
    /// ящик конца (из остальных той же дальности).
    static Peek dash(Range range, Dash speed, Nanoseconds start, Random& rng, Spot from = {});
    /// Стрейф на площадке (D-103), который начнётся в start: выход из-за
    /// ящика дальности range, как у Peek::start; на виду exposure противник
    /// бегает поперёк луча со скоростью speed между местом выхода и
    /// kStrafeSpan дальше от ящика, сначала — от ящика; разворот — через
    /// случайные kStrafeMinTurn…kStrafeMaxTurn и у края; затем прячется.
    /// Порядок обращений к rng — как у площадки, затем unit на каждый
    /// разворот по времени.
    static Peek strafe(Range range, Strafe speed, Nanoseconds start, Nanoseconds exposure,
                       Random& rng, Spot from = {});
    /// Выхода нет до until: противник ждёт (Game: честного выхода с места
    /// игрока не нашлось).
    static Peek idle(Arena arena, Nanoseconds until);

    /// Противник есть: вышел и ещё не ушёл (D-60).
    [[nodiscard]] bool present(Nanoseconds t) const { return t >= start_ && t < gone_at_; }
    /// Где противник в момент t (x и z центра в мире; до выхода и после
    /// ухода — в укрытии).
    [[nodiscard]] double x_at(Nanoseconds t) const;
    [[nodiscard]] double z_at(Nanoseconds t) const;
    /// Глубина укрытия: у прохода и площадки — z мира, у круга — от
    /// середины круга (у перебежки — в начале).
    [[nodiscard]] double z() const { return z_; }
    [[nodiscard]] Enemy enemy_at(Nanoseconds t) const {
        return core::enemy_at(x_at(t), z_at(t), ground_);
    }
    /// Пол этажа противника, м: у здания (D-103) — 0, 3 или 6; у прочих — 0.
    [[nodiscard]] double ground() const { return ground_; }
    /// Вышел из укрытия целиком и пошёл обратно: на виду — между ними.
    [[nodiscard]] Nanoseconds out_at() const { return out_at_; }
    [[nodiscard]] Nanoseconds back_at() const { return back_at_; }
    /// Стрейф (D-103): моменты разворотов на виду, по порядку; у прочих —
    /// пусто.
    [[nodiscard]] std::vector<Nanoseconds> turns() const;
    /// Перебежка (D-66): ящик, к которому бежит; у выхода — пусто.
    [[nodiscard]] std::optional<int> dash_to() const {
        return dash_to_ >= 0 ? std::optional<int>(dash_to_) : std::nullopt;
    }
    /// Ушёл обратно в укрытие: выход кончился.
    [[nodiscard]] bool gone(Nanoseconds t) const { return t >= gone_at_; }
    /// Виден ли противник в момент t игроку в at со взглядом v на поле f:
    /// он есть и хоть одна его точка не закрыта сценой и попадает на экран.
    [[nodiscard]] bool visible(Nanoseconds t, View v, Field f, Spot at = {}) const;
    /// Луч взгляда v игрока в at в момент t: голова или тело и расстояние
    /// до них; сцена ближе, противника нет или глаза игрока внутри него —
    /// пусто.
    [[nodiscard]] std::optional<PeekShot> shot(Nanoseconds t, View v, Spot at = {}) const;
    /// Куда попал луч взгляда (shot); мимо — None.
    [[nodiscard]] PeekHit hit(Nanoseconds t, View v, Spot at = {}) const {
        const std::optional<PeekShot> s = shot(t, v, at);
        return s ? s->where : PeekHit::None;
    }
    [[nodiscard]] int side() const { return side_; }
    /// Проход выхода у двух проходов: −1 — левый, +1 — правый; окно у
    /// здания (D-103): −1, 0, +1 слева направо; у прочих — 0.
    [[nodiscard]] int door() const { return door_; }
    /// Префайр (D-67): угол укрытия, из-за которого выйдет противник, — край
    /// стены прохода или ящика со стороны выхода, ближний к игроку (у круга
    /// — к середине круга); низ и верх метки — от kBodyHeight до kHeadTop.
    [[nodiscard]] Vec3 exit_corner() const;
    /// Признак (D-86): тень противника на полу — полоса вдоль края укрытия
    /// со стороны выхода, шириной kShadowOut, от kShadowFront перед углом до
    /// спины противника. У круга (D-103) тени нет — только шаги: пустая
    /// коробка в углу выхода.
    [[nodiscard]] Box shadow() const;
    /// Из at противник в момент t виден хоть одной точкой при каком-нибудь
    /// взгляде: его не закрывает сцена.
    [[nodiscard]] bool in_sight(Nanoseconds t, Spot at) const;
    /// Выход честный для игрока в at: в начале противник за укрытием, а
    /// когда вышел — его голова на виду (D-61). Перебежка — в начале и в
    /// конце за ящиками, на виду — не меньше kDashSeenShare пути, сквозь
    /// другие ящики не бежит (D-66). Стрейф — ещё голова на виду на всём
    /// пути, другие ящики не задевает (D-103).
    [[nodiscard]] bool fair_from(Spot at) const;
    /// Выход other мешает этому: оба на виду в одно время и в одном месте —
    /// у прохода (того же из двух) на близкой глубине (ходят от края до
    /// края), у окна здания — на том же этаже, на площадке и у круга — у
    /// одного ящика.
    [[nodiscard]] bool overlaps(const Peek& other) const;

private:
    /// Место в своей системе: поперёк (вбок от укрытия) и глубина. У круга
    /// (D-103) глубина — вдоль луча от середины круга к ящику, поперёк — вправо
    /// от него; у прочих сцен — x и z мира.
    [[nodiscard]] double lateral_at(Nanoseconds t) const;
    [[nodiscard]] double depth_at(Nanoseconds t) const;
    /// На виду: стоит на месте выхода или ходит.
    [[nodiscard]] double standing_x(Nanoseconds t) const;
    /// fair_from перебежки.
    [[nodiscard]] bool fair_dash_from(Spot at) const;
    /// Стрейф: место на виду в момент t (out_at_ ≤ t ≤ back_at_) — по
    /// изломам пути.
    [[nodiscard]] double strafe_x(Nanoseconds t) const;
    /// Выход у круга (D-103): ящик, своя система, глубина и места поперёк.
    void ring_start(double side, Random& rng, Spot from, double yaw);

    Arena arena_ = Arena::Doorway;
    int side_ = 1;  // −1 — слева, +1 — справа
    int door_ = 0;  // два прохода: −1 — левый, +1 — правый; окно здания; иначе 0
    int crate_ = -1;   // ящик площадки или круга (kRingCrates); иначе −1
    double ux_ = 0.0;  // своя система: глубина — вдоль (ux_, uz_),
    double uz_ = 1.0;  // поперёк — вдоль (uz_, −ux_)
    int dash_to_ = -1;        // перебежка: ящик конца; иначе −1
    double dash_to_z_ = 0.0;  // перебежка: глубина в конце
    double z_ = kEnemyNearZ;
    double ground_ = 0.0;    // пол этажа противника (D-103)
    double hidden_x_ = 0.0;  // в укрытии
    double out_x_ = 0.0;     // на виду
    // Ходит на виду между near_x_ и far_x_, начиная от out_x_ к far_x_.
    double near_x_ = 0.0;
    double far_x_ = 0.0;
    bool moving_ = false;
    // Стрейф (D-103): изломы пути на виду — момент и место поперёк, от
    // out_at_ до back_at_; у прочих — пусто.
    struct Knot {
        Nanoseconds at = 0;
        double x = 0.0;
    };
    std::vector<Knot> path_;
    Nanoseconds start_ = 0;    // начал выходить
    Nanoseconds out_at_ = 0;   // вышел
    Nanoseconds back_at_ = 0;  // пошёл обратно
    Nanoseconds gone_at_ = 0;  // скрылся
};

}  // namespace aim::core
