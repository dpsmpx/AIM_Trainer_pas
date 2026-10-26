#include "core/peek.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

namespace aim::core {

namespace {

double radians(double degrees) {
    return degrees * std::numbers::pi / 180.0;
}

double seconds(Nanoseconds value) {
    return static_cast<double>(value) / 1e9;
}

Nanoseconds after(double s) {
    return static_cast<Nanoseconds>(std::llround(std::max(s, 0.0) * 1e9));
}

double length(Vec3 a) {
    return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z);
}

// Точка на глубине z на прямой из from через (x, cz) — луч взгляда игрока
// мимо угла укрытия; from — перед углом (from.z < cz).
double past_corner(Spot from, double x, double cz, double z) {
    return from.x + (x - from.x) * (z - from.z) / (cz - from.z);
}

// Проём в стене: середина, полуширина и глубина стены — проход (D-58),
// два прохода (D-66), окно здания (D-103).
struct Opening {
    double center = 0.0;
    double half = kGapHalf;
    double near = kWallNear;
    double far = kWallFar;
};

// Видимый из from край проёма o на глубине z справа (side > 0) или слева:
// ближний к середине проёма из лучей мимо переднего и заднего угла стены.
// Прохода посередине из начала замера — луч через задний угол, kGapHalf ·
// z / kWallFar.
double gap_edge(int side, double z, Spot from, const Opening& o) {
    const double x = o.center + (side > 0 ? o.half : -o.half);
    const double front = past_corner(from, x, o.near, z);
    const double back = past_corner(from, x, o.far, z);
    return side > 0 ? std::min(front, back) : std::max(front, back);
}

// Тень укрытия с углами corners из from на глубине противника z (его тело
// — от z − half до z + half): левый и правый край; углы — дальше from.
struct Shade {
    double left = 0.0;
    double right = 0.0;
};
Shade corners_shade(const std::array<Crate, 4>& corners, double z, double half, Spot from) {
    Shade shade{std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
    for (const Crate& corner : corners)
        for (const double ez : {z - half, z + half}) {
            shade.left = std::min(shade.left, past_corner(from, corner.x, corner.z, ez));
            shade.right = std::max(shade.right, past_corner(from, corner.x, corner.z, ez));
        }
    return shade;
}

// Тень ящика площадки c из from на глубине противника z.
Shade crate_shade(const Crate& c, double z, Spot from) {
    return corners_shade({{{c.x - kCrateHalfWidth, c.z - kCrateHalfDepth},
                           {c.x - kCrateHalfWidth, c.z + kCrateHalfDepth},
                           {c.x + kCrateHalfWidth, c.z - kCrateHalfDepth},
                           {c.x + kCrateHalfWidth, c.z + kCrateHalfDepth}}},
                         z, kBodyHalfDepth, from);
}

// Углы ящика круга c (D-103) в мире.
std::array<Crate, 4> pillar_corners(const Crate& c) {
    return {{{c.x - kPillarHalf, c.z - kPillarHalf},
             {c.x - kPillarHalf, c.z + kPillarHalf},
             {c.x + kPillarHalf, c.z - kPillarHalf},
             {c.x + kPillarHalf, c.z + kPillarHalf}}};
}

// Ящики — от ближних к дальним: ящики одной дальности идут подряд.
constexpr bool crates_by_depth() {
    for (std::size_t i = 1; i < kCrates.size(); ++i)
        if (kCrates.at(i).z < kCrates.at(i - 1).z) return false;
    return true;
}
static_assert(crates_by_depth());

// Тело противника e задевает коробку b в плане.
bool body_touches(const Enemy& e, const Box& b) {
    return e.body.max.x > b.min.x && e.body.min.x < b.max.x && e.body.max.z > b.min.z &&
           e.body.min.z < b.max.z;
}

bool inside(const Box& b, Vec3 p) {
    return p.x >= b.min.x && p.x <= b.max.x && p.y >= b.min.y && p.y <= b.max.y && p.z >= b.min.z &&
           p.z <= b.max.z;
}

Box crate_box(const Crate& c) {
    return {{c.x - kCrateHalfWidth, 0.0, c.z - kCrateHalfDepth},
            {c.x + kCrateHalfWidth, kCrateHeight, c.z + kCrateHalfDepth}};
}

double degrees(double radians) {
    return radians * 180.0 / std::numbers::pi;
}

// Стены вокруг сцены: слева, справа, спереди и сзади, толщиной 1 м.
std::vector<Box> walls_around(double half_width, double back_z, double far_z, double height) {
    const double w = half_width;
    return {
        {{-w - 1, 0.0, back_z - 1}, {-w, height, far_z + 1}},
        {{w, 0.0, back_z - 1}, {w + 1, height, far_z + 1}},
        {{-w - 1, 0.0, far_z}, {w + 1, height, far_z + 1}},
        {{-w - 1, 0.0, back_z - 1}, {w + 1, height, back_z}},
    };
}

Scene doorway_scene() {
    Scene s;
    constexpr double kBack = -4.0;
    constexpr double kFar = 12.4;
    s.floor = {{-kWallHalfWidth, -0.1, kBack}, {kWallHalfWidth, 0.0, kFar}};
    s.bounds = walls_around(kWallHalfWidth, kBack, kFar, 4.0);
    s.obstacles = {
        {{-kWallHalfWidth, 0.0, kWallNear}, {-kGapHalf, kWallHeight, kWallFar}},
        {{kGapHalf, 0.0, kWallNear}, {kWallHalfWidth, kWallHeight, kWallFar}},
    };
    return s;
}

// Стена с двумя проходами (D-66): та же стена, что у прохода, проходы —
// серединами на ±kDoorsOffset.
Scene doors_scene() {
    Scene s = doorway_scene();
    constexpr double kInner = kDoorsOffset - kGapHalf;
    constexpr double kOuter = kDoorsOffset + kGapHalf;
    s.obstacles = {
        {{-kWallHalfWidth, 0.0, kWallNear}, {-kOuter, kWallHeight, kWallFar}},
        {{-kInner, 0.0, kWallNear}, {kInner, kWallHeight, kWallFar}},
        {{kOuter, 0.0, kWallNear}, {kWallHalfWidth, kWallHeight, kWallFar}},
    };
    return s;
}

Scene yard_scene() {
    Scene s;
    constexpr double kHalf = 15.0;
    constexpr double kBack = -5.0;
    constexpr double kFar = 55.0;
    s.floor = {{-kHalf, -0.1, kBack}, {kHalf, 0.0, kFar}};
    s.bounds = walls_around(kHalf, kBack, kFar, 4.0);
    for (const Crate& c : kCrates)
        s.obstacles.push_back(crate_box(c));
    return s;
}

// Круг (D-103): ящики kRingCrates вокруг начала замера, края — квадрат
// kRingHalf.
Scene ring_scene() {
    Scene s;
    s.floor = {{-kRingHalf, -0.1, -kRingHalf}, {kRingHalf, 0.0, kRingHalf}};
    s.bounds = walls_around(kRingHalf, -kRingHalf, kRingHalf, 4.0);
    for (const Crate& c : kRingCrates)
        s.obstacles.push_back({{c.x - kPillarHalf, 0.0, c.z - kPillarHalf},
                               {c.x + kPillarHalf, kCrateHeight, c.z + kPillarHalf}});
    return s;
}

// Здание (D-103): фасад — простенки во всю высоту и в столбцах окон куски
// между окнами (так внутренняя грань куска всегда за ближним к игроку
// соседом: полоса во всю ширину рисовалась бы после простенков, и её
// нижняя грань ложилась бы на них). Края сцены — её стены высотой в
// здание, дальняя — задняя стена комнат. Перекрытия этажей и крыша — тоже
// к краям: они всегда за фасадом и рисуются до него и противников.
Scene facade_scene() {
    Scene s;
    constexpr double kBack = -4.0;
    constexpr double kHeight = kFloors * kFloorHeight;
    s.floor = {{-kFacadeHalf, -0.1, kBack}, {kFacadeHalf, 0.0, kFacadeBack}};
    s.bounds = walls_around(kFacadeHalf, kBack, kFacadeBack, kHeight);
    const auto wall = [&](double x1, double y1, double x2, double y2) {
        s.obstacles.push_back({{x1, y1, kFacadeNear}, {x2, y2, kFacadeFar}});
    };
    double x = -kFacadeHalf;
    for (const int window : {-1, 0, 1}) {
        const double left = window * kWindowSpacing - kWindowHalf;
        const double right = left + 2 * kWindowHalf;
        wall(x, 0.0, left, kHeight);
        wall(left, 0.0, right, kSillHeight);
        for (int level = 0; level < kFloors; ++level) {
            const double y0 = level * kFloorHeight;
            const bool top = level + 1 == kFloors;
            wall(left, y0 + kLintelHeight, right, y0 + kFloorHeight + (top ? 0.0 : kSillHeight));
        }
        x = right;
    }
    wall(x, 0.0, kFacadeHalf, kHeight);
    // Перекрытия над этажами (над верхним — крыша).
    for (int level = 1; level <= kFloors; ++level) {
        const double ceiling = level * kFloorHeight;
        s.bounds.push_back({{-kFacadeHalf, ceiling - kSlabThickness, kFacadeFar},
                            {kFacadeHalf, ceiling, kFacadeBack}});
    }
    return s;
}

// Круг игрока в at задевает коробку b в плане.
bool touches(Spot at, const Box& b) {
    const Vec3 n = nearest_on(b, {at.x, b.min.y, at.z});
    return std::hypot(at.x - n.x, at.z - n.z) < kPlayerRadius;
}

bool blocked(Spot at, const Scene& s) {
    const auto hit = [&](const Box& b) { return touches(at, b); };
    return std::any_of(s.bounds.begin(), s.bounds.end(), hit) ||
           std::any_of(s.obstacles.begin(), s.obstacles.end(), hit);
}

// Ближняя коробка сцены на луче: расстояние; нет — бесконечность.
double scene_hit(const Scene& s, Vec3 from, Vec3 dir) {
    double nearest = std::numeric_limits<double>::infinity();
    const auto check = [&](const Box& b) {
        if (const std::optional<double> d = ray_box(from, dir, b)) nearest = std::min(nearest, *d);
    };
    check(s.floor);
    for (const Box& b : s.bounds)
        check(b);
    for (const Box& b : s.obstacles)
        check(b);
    return nearest;
}

// Из глаз игрока в at точку p не закрывает сцена s.
bool clear_line(const Scene& s, Spot at, Vec3 p) {
    const Vec3 from = eye(at);
    const Vec3 to{p.x - from.x, p.y - from.y, p.z - from.z};
    const double d = length(to);
    return scene_hit(s, from, {to.x / d, to.y / d, to.z / d}) >= d - 1e-6;
}

// Хоть одна точка противника e видна из at сквозь сцену s и проходит
// on_screen: точки передней грани тела (передняя — та, что к игроку),
// середина головы и четыре вертикальных ребра тела. Из-за угла первой
// выходит боковая грань, её дальнее ребро — раньше передней грани: без рёбер
// показ запаздывал на кадры (D-12). Видна точка коробки сквозь сцену — видна
// и коробка: луч к точке входит в неё через грань к игроку.
template <typename OnScreen>
bool any_seen(const Enemy& e, const Scene& s, Spot at, OnScreen on_screen) {
    const auto seen = [&](Vec3 p) { return on_screen(p) && clear_line(s, at, p); };
    constexpr double kInset = 0.02;
    const Box& b = e.body;
    const double z = eye(at).z <= b.min.z ? b.min.z : b.max.z;
    // Высоты — от пола этажа противника (D-103).
    const std::array<double, 3> heights{b.min.y + 0.1, b.min.y + 0.7, b.min.y + kBodyHeight - 0.05};
    for (const double x : {b.min.x + kInset, (b.min.x + b.max.x) / 2, b.max.x - kInset})
        for (const double y : heights)
            if (seen({x, y, z})) return true;
    if (seen(head_center(e))) return true;
    for (const double x : {b.min.x + kInset, b.max.x - kInset})
        for (const double ez : {b.min.z + kInset, b.max.z - kInset})
            for (const double y : heights)
                if (seen({x, y, ez})) return true;
    return false;
}

}  // namespace

View turned(View v, double dx, double dy, double sensitivity) {
    const double k = sensitivity * kDegreesPerCount;
    v.pitch = std::clamp(v.pitch - dy * k, -kMaxPitch, kMaxPitch);
    v.yaw = std::remainder(v.yaw + dx * k, 360.0);
    if (v.yaw <= -180.0) v.yaw += 360.0;
    return v;
}

Vec3 eye(Spot at) {
    return {at.x, at.eye, at.z};
}

Vec3 direction(View v) {
    const double yaw = radians(v.yaw);
    const double pitch = radians(v.pitch);
    return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
}

View view_at(Vec3 p, Spot at) {
    const Vec3 e = eye(at);
    const double dx = p.x - e.x;
    const double dy = p.y - e.y;
    const double dz = p.z - e.z;
    constexpr double kDegrees = 180.0 / std::numbers::pi;
    return {std::atan2(dx, dz) * kDegrees, std::atan2(dy, std::hypot(dx, dz)) * kDegrees};
}

Vec3 to_view(Vec3 p, View v, Spot at) {
    const Vec3 e = eye(at);
    const Vec3 q{p.x - e.x, p.y - e.y, p.z - e.z};
    const double yaw = radians(v.yaw);
    const double pitch = radians(v.pitch);
    // Сначала рыскание (вокруг y), потом тангаж (вокруг новой оси x).
    const double x1 = q.x * std::cos(yaw) - q.z * std::sin(yaw);
    const double z1 = q.x * std::sin(yaw) + q.z * std::cos(yaw);
    const double y2 = q.y * std::cos(pitch) - z1 * std::sin(pitch);
    const double z2 = q.y * std::sin(pitch) + z1 * std::cos(pitch);
    return {x1, y2, z2};
}

std::optional<Vec2> project_view(Vec3 c, Field f) {
    if (c.z < kNearPlane) return std::nullopt;
    const double focal = (f.h / 2.0) / kHalfFovTan;
    return Vec2{f.w / 2.0 + focal * c.x / c.z, f.h / 2.0 - focal * c.y / c.z};
}

std::optional<Vec2> project(Vec3 p, View v, Field f, Spot at) {
    return project_view(to_view(p, v, at), f);
}

double angle_to(View v, Vec3 p, Spot at) {
    const Vec3 e = eye(at);
    const Vec3 to{p.x - e.x, p.y - e.y, p.z - e.z};
    const double d = length(to);
    if (d <= 0.0) return 0.0;
    const Vec3 dir = direction(v);
    const double cos = std::clamp((dir.x * to.x + dir.y * to.y + dir.z * to.z) / d, -1.0, 1.0);
    return std::acos(cos) * 180.0 / std::numbers::pi;
}

Vec3 nearest_on(const Box& b, Vec3 p) {
    return {std::clamp(p.x, b.min.x, b.max.x), std::clamp(p.y, b.min.y, b.max.y),
            std::clamp(p.z, b.min.z, b.max.z)};
}

std::optional<double> ray_box(Vec3 origin, Vec3 dir, const Box& b) {
    double near = 0.0;
    double far = std::numeric_limits<double>::infinity();
    const auto slab = [&](double o, double d, double lo, double hi) {
        if (std::abs(d) < 1e-12) return o >= lo && o <= hi;
        double t1 = (lo - o) / d;
        double t2 = (hi - o) / d;
        if (t1 > t2) std::swap(t1, t2);
        near = std::max(near, t1);
        far = std::min(far, t2);
        return near <= far;
    };
    if (!slab(origin.x, dir.x, b.min.x, b.max.x) || !slab(origin.y, dir.y, b.min.y, b.max.y) ||
        !slab(origin.z, dir.z, b.min.z, b.max.z))
        return std::nullopt;
    return near;
}

const Scene& scene_of(Arena a) {
    static const Scene doorway = doorway_scene();
    static const Scene yard = yard_scene();
    static const Scene doors = doors_scene();
    static const Scene ring = ring_scene();
    static const Scene facade = facade_scene();
    switch (a) {
        case Arena::Yard: return yard;
        case Arena::Doors: return doors;
        case Arena::Ring: return ring;
        case Arena::Facade: return facade;
        case Arena::Doorway: break;
    }
    return doorway;
}

CrateSpan crates_of(Range r) {
    double from = kNearFrom;
    double to = kFarTo;
    switch (r) {
        case Range::Near: to = kMidFrom; break;
        case Range::Mid:
            from = kMidFrom;
            to = kFarFrom;
            break;
        case Range::Far: from = kFarFrom; break;
        case Range::Any: break;
    }
    // Ящики — по глубине противника за ними; одной дальности — подряд.
    CrateSpan span{-1, -1};
    for (int i = 0; i < static_cast<int>(kCrates.size()); ++i) {
        const double z = enemy_depth(kCrates.at(static_cast<std::size_t>(i)));
        if (z < from || z >= to) continue;
        if (span.first < 0) span.first = i;
        span.end = i + 1;
    }
    return span;
}

Spot walked(Spot at, std::uint8_t keys, double yaw, Nanoseconds dt, const Scene& s, double speed) {
    double forward = 0.0;
    double right = 0.0;
    if ((keys & kWalkForward) != 0) forward += 1.0;
    if ((keys & kWalkBack) != 0) forward -= 1.0;
    if ((keys & kWalkRight) != 0) right += 1.0;
    if ((keys & kWalkLeft) != 0) right -= 1.0;
    const double norm = std::hypot(forward, right);
    if (norm == 0.0 || dt == 0) return at;
    // Вперёд — (sin, cos) рыскания, вправо — (cos, −sin).
    const double r = radians(yaw);
    const double dx = (right * std::cos(r) + forward * std::sin(r)) / norm;
    const double dz = (-right * std::sin(r) + forward * std::cos(r)) / norm;
    // Мелкими шагами, по осям отдельно: сквозь тонкую стену не проскочить,
    // вдоль стены — скользить.
    constexpr double kStep = 0.05;
    const double distance = speed * seconds(dt);
    const int steps = std::max(1, static_cast<int>(std::ceil(distance / kStep)));
    const double step = distance / steps;
    for (int i = 0; i < steps; ++i) {
        const Spot along_x{at.x + dx * step, at.z};
        if (!blocked(along_x, s)) at = along_x;
        const Spot along_z{at.x, at.z + dz * step};
        if (!blocked(along_z, s)) at = along_z;
    }
    return at;
}

Stance stepped(Stance s, std::uint8_t keys, Nanoseconds dt) {
    const double t = seconds(dt);
    // Прыжок — по нажатию, только с пола: зажатый прыжок после приземления
    // не повторяется.
    const bool jump = (keys & kWalkJump) != 0;
    if (jump && !s.jump_held && !airborne(s)) s.rise = kJumpSpeed;
    s.jump_held = jump;
    if (airborne(s)) {
        s.lift += s.rise * t - kGravity * t * t / 2;
        s.rise -= kGravity * t;
        if (s.lift <= 0.0 && s.rise <= 0.0) {
            s.lift = 0.0;
            s.rise = 0.0;
        }
    }
    const double target = (keys & kWalkCrouch) != 0 ? 1.0 : 0.0;
    const double step = t / seconds(kCrouchTime);
    s.crouch =
        target > s.crouch ? std::min(target, s.crouch + step) : std::max(target, s.crouch - step);
    return s;
}

double eye_height(const Stance& s) {
    return kEyeHeight - kCrouchDrop * s.crouch + s.lift;
}

double walk_speed(const Stance& s) {
    return kWalkSpeed * (1.0 - (1.0 - kCrouchSpeedShare) * s.crouch);
}

Enemy enemy_at(double x, double z, double ground) {
    return {.body = {{x - kBodyHalfWidth, ground, z - kBodyHalfDepth},
                     {x + kBodyHalfWidth, ground + kBodyHeight, z + kBodyHalfDepth}},
            .head = {{x - kHeadHalf, ground + kBodyHeight, z - kHeadHalf},
                     {x + kHeadHalf, ground + kHeadTop, z + kHeadHalf}}};
}

Vec3 head_center(const Enemy& e) {
    return {(e.head.min.x + e.head.max.x) / 2, (e.head.min.y + e.head.max.y) / 2,
            (e.head.min.z + e.head.max.z) / 2};
}

Peek Peek::start(Arena arena, Range range, Nanoseconds start, Nanoseconds exposure, bool moving,
                 Random& rng, Spot from, double yaw) {
    Peek p;
    p.arena_ = arena;
    p.side_ = rng.between(0, 1) == 0 ? -1 : 1;
    const double side = p.side_;
    if (arena == Arena::Ring) {
        p.ring_start(side, rng, from, yaw);
    } else if (arena != Arena::Yard) {
        // Два прохода (D-66): выход — у края левого или правого; у прохода
        // посередине обращений к rng столько же, сколько было. Здание
        // (D-103): этаж и окно, противник — в комнате за окном.
        Opening opening;
        double near_z = kEnemyNearZ;
        double far_z = kEnemyFarZ;
        if (arena == Arena::Doors) {
            p.door_ = rng.between(0, 1) == 0 ? -1 : 1;
            opening.center = p.door_ * kDoorsOffset;
        } else if (arena == Arena::Facade) {
            p.ground_ = rng.between(0, kFloors - 1) * kFloorHeight;
            p.door_ = rng.between(0, 2) - 1;
            opening = {.center = p.door_ * kWindowSpacing,
                       .half = kWindowHalf,
                       .near = kFacadeNear,
                       .far = kFacadeFar};
            near_z = kFacadeFar + 0.6;
            far_z = kFacadeBack - 1.4;
        }
        // Края — с места игрока перед стеной; из проёма и из-за стены — из
        // начала замера: оттуда выход не честен, Game возьмёт другой.
        const Spot at = from.z < opening.near - kPlayerRadius ? from : Spot{};
        p.z_ = near_z + rng.unit() * (far_z - near_z);
        const double right = gap_edge(1, p.z_, at, opening);
        const double left = gap_edge(-1, p.z_, at, opening);
        // За стеной — целиком; на виду — целиком, на случайном шаге от края;
        // ходит по проходу от края до края.
        const double step = rng.unit() * 0.6;
        const double inner_right = right - kBodyHalfWidth - 0.1;
        const double inner_left = left + kBodyHalfWidth + 0.1;
        if (side > 0) {
            p.hidden_x_ = right + kBodyHalfWidth + 0.3;
            p.out_x_ = inner_right - step;
            p.near_x_ = inner_right;
            p.far_x_ = inner_left;
        } else {
            p.hidden_x_ = left - kBodyHalfWidth - 0.3;
            p.out_x_ = inner_left + step;
            p.near_x_ = inner_left;
            p.far_x_ = inner_right;
        }
    } else {
        // За ящиком дальности — в его тени с места игрока (игрок за ящиком
        // или вровень — тень из начала замера); выходит вбок из тени
        // целиком, на случайном шаге от края; ходит дальше от ящика и
        // обратно.
        const CrateSpan span = crates_of(range);
        p.crate_ = rng.between(span.first, span.end - 1);
        const Crate& crate = kCrates.at(static_cast<std::size_t>(p.crate_));
        p.z_ = enemy_depth(crate);
        const Spot at = from.z < crate.z - kCrateHalfDepth - kPlayerRadius ? from : Spot{};
        const Shade shade = crate_shade(crate, p.z_, at);
        p.hidden_x_ = (shade.left + shade.right) / 2;
        const double edge = side < 0 ? shade.left : shade.right;
        p.out_x_ = edge + side * (kBodyHalfWidth + 0.1 + rng.unit() * 0.5);
        p.near_x_ = p.out_x_;
        p.far_x_ = p.out_x_ + side * 1.5;
    }
    // Противник — внутри сцены: в краевую стену не заходит. У круга места —
    // поперёк луча от середины, до краёв далеко.
    const double limit = scene_of(arena).floor.max.x - kBodyHalfWidth - 0.2;
    if (arena != Arena::Ring)
        for (double* x : {&p.hidden_x_, &p.out_x_, &p.near_x_, &p.far_x_})
            *x = std::clamp(*x, -limit, limit);
    p.moving_ = moving;
    p.start_ = start;
    p.out_at_ = start + after(std::abs(p.hidden_x_ - p.out_x_) / kPeekSpeed);
    p.back_at_ = p.out_at_ + exposure;
    p.gone_at_ = p.back_at_ + after(std::abs(p.hidden_x_ - p.standing_x(p.back_at_)) / kPeekSpeed);
    return p;
}

void Peek::ring_start(double side, Random& rng, Spot from, double yaw) {
    // Ящик — вне взгляда: в kFlankMinAngle от него и дальше с места игрока;
    // такого нет (не бывает: ящики — через 45°) — любой.
    std::array<int, kRingCrates.size()> away{};
    int count = 0;
    for (int i = 0; i < static_cast<int>(kRingCrates.size()); ++i) {
        const Crate& c = kRingCrates.at(static_cast<std::size_t>(i));
        const double bearing = degrees(std::atan2(c.x - from.x, c.z - from.z));
        if (std::abs(std::remainder(bearing - yaw, 360.0)) >= kFlankMinAngle)
            away.at(static_cast<std::size_t>(count++)) = i;
    }
    if (count == 0) {
        for (int i = 0; i < static_cast<int>(away.size()); ++i)
            away.at(static_cast<std::size_t>(i)) = i;
        count = static_cast<int>(away.size());
    }
    crate_ = away.at(static_cast<std::size_t>(rng.between(0, count - 1)));
    const Crate& crate = kRingCrates.at(static_cast<std::size_t>(crate_));
    // Своя система: глубина — по лучу из середины круга через ящик, поперёк
    // — вправо от него; ящик в ней — ромб или квадрат.
    const double r = std::hypot(crate.x, crate.z);
    ux_ = crate.x / r;
    uz_ = crate.z / r;
    const auto local = [&](double x, double z) {
        return Crate{x * uz_ - z * ux_, x * ux_ + z * uz_};
    };
    std::array<Crate, 4> corners = pillar_corners(crate);
    double nearest = std::numeric_limits<double>::infinity();
    double farthest = -nearest;
    for (Crate& c : corners) {
        c = local(c.x, c.z);
        nearest = std::min(nearest, c.z);
        farthest = std::max(farthest, c.z);
    }
    // Тело — коробка вдоль осей мира: в своей системе его полуширина и
    // полутолщина — проекции.
    const double half_across = kBodyHalfWidth * std::abs(uz_) + kBodyHalfDepth * std::abs(ux_);
    const double half_along = kBodyHalfWidth * std::abs(ux_) + kBodyHalfDepth * std::abs(uz_);
    z_ = farthest + half_along + 0.15;
    // Тень — с места игрока перед ящиком; рядом с ним или за ним — из
    // середины круга (честный выход Game проверит с места игрока).
    const Crate me = local(from.x, from.z);
    const Spot at = me.z < nearest - kPlayerRadius ? Spot{me.x, me.z, from.eye} : Spot{};
    const Shade shade = corners_shade(corners, z_, half_along, at);
    hidden_x_ = (shade.left + shade.right) / 2;
    const double edge = side < 0 ? shade.left : shade.right;
    out_x_ = edge + side * (half_across + 0.1 + rng.unit() * 0.5);
    near_x_ = out_x_;
    far_x_ = out_x_ + side * 1.5;
}

double dash_speed(Dash d) {
    switch (d) {
        case Dash::Walk: return kDashWalkSpeed;
        case Dash::Knife: return kDashKnifeSpeed;
        case Dash::Run:
        case Dash::None: break;
    }
    return kDashRunSpeed;
}

Peek Peek::dash(Range range, Dash speed, Nanoseconds start, Random& rng, Spot from) {
    Peek p;
    p.arena_ = Arena::Yard;
    const CrateSpan span = crates_of(range);
    p.crate_ = rng.between(span.first, span.end - 1);
    // Конец — другой ящик той же дальности.
    const int other = rng.between(span.first, std::max(span.first, span.end - 2));
    p.dash_to_ = other >= p.crate_ ? std::min(other + 1, span.end - 1) : other;
    const Crate& a = kCrates.at(static_cast<std::size_t>(p.crate_));
    const Crate& b = kCrates.at(static_cast<std::size_t>(p.dash_to_));
    // Тени — с места игрока перед ящиком, как у выхода.
    const auto shade_center = [&](const Crate& c, double z) {
        const Spot at = from.z < c.z - kCrateHalfDepth - kPlayerRadius ? from : Spot{};
        const Shade shade = crate_shade(c, z, at);
        return (shade.left + shade.right) / 2;
    };
    p.z_ = enemy_depth(a);
    p.dash_to_z_ = enemy_depth(b);
    p.hidden_x_ = shade_center(a, p.z_);
    p.out_x_ = shade_center(b, p.dash_to_z_);
    p.side_ = p.out_x_ >= p.hidden_x_ ? 1 : -1;
    p.start_ = start;
    const double length = std::hypot(p.out_x_ - p.hidden_x_, p.dash_to_z_ - p.z_);
    p.gone_at_ = start + after(length / dash_speed(speed));
    p.out_at_ = start;
    p.back_at_ = p.gone_at_;
    return p;
}

double strafe_speed(Strafe s) {
    return s == Strafe::Walk ? kStrafeWalkSpeed : kStrafeRunSpeed;
}

Peek Peek::strafe(Range range, Strafe speed, Nanoseconds start, Nanoseconds exposure, Random& rng,
                  Spot from) {
    // Выход — как у площадки, стоя; на виду — путь изломами: сначала от
    // ящика, разворот — по времени и у края полосы.
    Peek p = Peek::start(Arena::Yard, range, start, exposure, false, rng, from);
    const double v = strafe_speed(speed);
    const double limit = scene_of(Arena::Yard).floor.max.x - kBodyHalfWidth - 0.2;
    const double lo =
        std::clamp(std::min(p.out_x_, p.out_x_ + p.side_ * kStrafeSpan), -limit, limit);
    const double hi =
        std::clamp(std::max(p.out_x_, p.out_x_ + p.side_ * kStrafeSpan), -limit, limit);
    const auto next_turn = [&](Nanoseconds from_t) {
        const double share = rng.unit();
        return from_t + kStrafeMinTurn +
               static_cast<Nanoseconds>(
                   std::llround(share * static_cast<double>(kStrafeMaxTurn - kStrafeMinTurn)));
    };
    double x = p.out_x_;
    double dir = p.side_;
    Nanoseconds t = p.out_at_;
    p.path_.push_back({t, x});
    Nanoseconds turn = next_turn(t);
    while (t < p.back_at_) {
        const Nanoseconds until = std::min(turn, p.back_at_);
        const double edge = dir > 0 ? hi : lo;
        const double to_edge = (edge - x) * dir;
        if (to_edge <= 0.0) {
            dir = -dir;  // у края: дальше некуда
            continue;
        }
        const Nanoseconds edge_at = t + after(to_edge / v);
        if (edge_at < until) {
            t = edge_at;
            x = edge;
            dir = -dir;
            p.path_.push_back({t, x});
            continue;
        }
        x += dir * v * seconds(until - t);
        t = until;
        p.path_.push_back({t, x});
        if (t >= p.back_at_) break;
        dir = -dir;
        turn = next_turn(t);
    }
    p.gone_at_ = p.back_at_ + after(std::abs(p.hidden_x_ - x) / kPeekSpeed);
    return p;
}

Peek Peek::idle(Arena arena, Nanoseconds until) {
    Peek p;
    p.arena_ = arena;
    p.start_ = until;
    p.out_at_ = until;
    p.back_at_ = until;
    p.gone_at_ = until;
    return p;
}

double Peek::strafe_x(Nanoseconds t) const {
    if (t <= path_.front().at) return path_.front().x;
    if (t >= path_.back().at) return path_.back().x;
    const auto next = std::upper_bound(path_.begin(), path_.end(), t,
                                       [](Nanoseconds v, const Knot& k) { return v < k.at; });
    const Knot& b = *next;
    const Knot& a = *(next - 1);
    const double share = seconds(t - a.at) / seconds(b.at - a.at);
    return a.x + (b.x - a.x) * share;
}

std::vector<Nanoseconds> Peek::turns() const {
    // Изломы между первым и последним: первый — выход, последний — уход.
    std::vector<Nanoseconds> out;
    for (std::size_t i = 1; i + 1 < path_.size(); ++i)
        out.push_back(path_[i].at);
    return out;
}

double Peek::standing_x(Nanoseconds t) const {
    if (!path_.empty()) return strafe_x(t);
    if (!moving_) return out_x_;
    // Туда и обратно между near_x_ и far_x_, от out_x_ к far_x_: путь «от
    // края к краю» развёрнут в прямую и сложен обратно.
    const double span = std::abs(far_x_ - near_x_);
    if (span <= 0.0) return out_x_;
    const double toward = far_x_ > near_x_ ? 1.0 : -1.0;
    const double walked_m = kStrafeSpeed * seconds(t > out_at_ ? t - out_at_ : 0);
    const double folded = std::fmod(std::abs(out_x_ - near_x_) + walked_m, 2.0 * span);
    const double along = folded <= span ? folded : 2.0 * span - folded;
    return near_x_ + toward * along;
}

double Peek::depth_at(Nanoseconds t) const {
    if (dash_to_ < 0 || t <= start_) return z_;
    if (t >= gone_at_) return dash_to_z_;
    const double share = seconds(t - start_) / seconds(gone_at_ - start_);
    return z_ + (dash_to_z_ - z_) * share;
}

double Peek::lateral_at(Nanoseconds t) const {
    // Перебежка (D-66): по прямой от тени к тени, не останавливаясь.
    if (dash_to_ >= 0) {
        if (t <= start_) return hidden_x_;
        if (t >= gone_at_) return out_x_;
        const double share = seconds(t - start_) / seconds(gone_at_ - start_);
        return hidden_x_ + (out_x_ - hidden_x_) * share;
    }
    if (t <= start_ || t >= gone_at_) return hidden_x_;
    if (t < out_at_) {
        const double share = seconds(t - start_) / seconds(out_at_ - start_);
        return hidden_x_ + (out_x_ - hidden_x_) * share;
    }
    if (t < back_at_) return standing_x(t);
    const double from = standing_x(back_at_);
    const double share = seconds(t - back_at_) / seconds(gone_at_ - back_at_);
    return from + (hidden_x_ - from) * share;
}

// Своя система — в мир: у прохода и площадки (ux_ = 0, uz_ = 1) — как
// есть.
double Peek::x_at(Nanoseconds t) const {
    return lateral_at(t) * uz_ + depth_at(t) * ux_;
}

double Peek::z_at(Nanoseconds t) const {
    return depth_at(t) * uz_ - lateral_at(t) * ux_;
}

Vec3 Peek::exit_corner() const {
    if (arena_ == Arena::Ring) {
        // Угол ящика, дальний в сторону выхода; из двух таких — ближний к
        // середине круга.
        const Crate& crate = kRingCrates.at(static_cast<std::size_t>(std::max(crate_, 0)));
        Crate best = crate;
        double best_across = -std::numeric_limits<double>::infinity();
        double best_along = 0.0;
        for (const Crate& c : pillar_corners(crate)) {
            const double across = side_ * (c.x * uz_ - c.z * ux_);
            const double along = c.x * ux_ + c.z * uz_;
            if (across > best_across + 1e-9 ||
                (std::abs(across - best_across) <= 1e-9 && along < best_along)) {
                best = c;
                best_across = across;
                best_along = along;
            }
        }
        return {best.x, kBodyHeight, best.z};
    }
    if (arena_ == Arena::Yard) {
        const Crate& c = kCrates.at(static_cast<std::size_t>(std::max(crate_, 0)));
        return {c.x + side_ * kCrateHalfWidth, kBodyHeight, c.z - kCrateHalfDepth};
    }
    if (arena_ == Arena::Facade)
        return {door_ * kWindowSpacing + side_ * kWindowHalf, ground_ + kBodyHeight, kFacadeNear};
    return {door_ * kDoorsOffset + side_ * kGapHalf, kBodyHeight, kWallNear};
}

Box Peek::shadow() const {
    // Полоса вдоль края укрытия со стороны выхода (exit_corner): наружу на
    // kShadowOut, от kShadowFront перед углом до спины противника. Тень
    // только за укрытием на полу почти не видна: пол — под скользящим
    // углом. Перебежка — со стороны второго ящика.
    const Vec3 corner = exit_corner();
    if (arena_ == Arena::Ring) return {{corner.x, 0.0, corner.z}, {corner.x, 0.0, corner.z}};
    const double toward = out_x_ >= hidden_x_ ? 1.0 : -1.0;
    const double out = corner.x + toward * kShadowOut;
    // У здания (D-103) — только в комнате: перед фасадом пола этажа нет.
    const double front = arena_ == Arena::Facade ? kFacadeFar : corner.z - kShadowFront;
    return {{std::min(corner.x, out), ground_, front},
            {std::max(corner.x, out), ground_ + kShadowHeight, z_ + kBodyHalfDepth}};
}

bool Peek::overlaps(const Peek& other) const {
    if (start_ >= other.gone_at_ || other.start_ >= gone_at_) return false;
    if (arena_ != other.arena_) return false;
    if (arena_ == Arena::Yard || arena_ == Arena::Ring) {
        // Перебежка занимает оба своих ящика (D-66).
        const auto uses = [](const Peek& p, int crate) {
            return p.crate_ == crate || p.dash_to_ == crate;
        };
        return uses(other, crate_) || (dash_to_ >= 0 && uses(other, dash_to_));
    }
    return door_ == other.door_ && ground_ == other.ground_ &&
           std::abs(z_ - other.z_) < 2 * kBodyHalfDepth + 0.2;
}

bool Peek::visible(Nanoseconds t, View v, Field f, Spot at) const {
    if (!present(t)) return false;
    const auto on_screen = [&](Vec3 p) {
        const std::optional<Vec2> q = project(p, v, f, at);
        return q && q->x >= 0.0 && q->x <= f.w && q->y >= 0.0 && q->y <= f.h;
    };
    return any_seen(enemy_at(t), scene_of(arena_), at, on_screen);
}

bool Peek::in_sight(Nanoseconds t, Spot at) const {
    if (!present(t)) return false;
    return any_seen(enemy_at(t), scene_of(arena_), at, [](Vec3) { return true; });
}

bool Peek::fair_from(Spot at) const {
    if (dash_to_ >= 0) return fair_dash_from(at);
    const Scene& s = scene_of(arena_);
    if (in_sight(start_, at) || !clear_line(s, at, head_center(enemy_at(out_at_)))) return false;
    if (path_.empty()) return true;
    // Стрейф (D-103): голова на виду на всём пути, другие ящики он не
    // задевает.
    for (Nanoseconds t = out_at_; t <= back_at_; t += ms(50)) {
        const Enemy e = enemy_at(t);
        if (!clear_line(s, at, head_center(e))) return false;
        for (std::size_t c = 0; c < s.obstacles.size(); ++c)
            if (static_cast<int>(c) != crate_ && body_touches(e, s.obstacles[c])) return false;
    }
    return true;
}

bool Peek::fair_dash_from(Spot at) const {
    // В начале и в конце — в тени ящиков: из ниоткуда не появляется и в
    // никуда не пропадает.
    if (in_sight(start_ + 1, at) || in_sight(gone_at_ - 1, at)) return false;
    // Сквозь другие ящики не бежит: тело на пути их не задевает.
    const Scene& s = scene_of(Arena::Yard);
    constexpr int kSamples = 40;
    int seen = 0;
    for (int i = 1; i < kSamples; ++i) {
        const Nanoseconds t = start_ + (gone_at_ - start_) * static_cast<Nanoseconds>(i) / kSamples;
        const Enemy e = enemy_at(t);
        for (std::size_t c = 0; c < s.obstacles.size(); ++c) {
            if (static_cast<int>(c) == crate_ || static_cast<int>(c) == dash_to_) continue;
            if (body_touches(e, s.obstacles[c])) return false;
        }
        if (in_sight(t, at)) ++seen;
    }
    return seen >= static_cast<int>(std::ceil(kDashSeenShare * (kSamples - 1)));
}

std::optional<PeekShot> Peek::shot(Nanoseconds t, View v, Spot at) const {
    if (!present(t)) return std::nullopt;
    const Enemy e = enemy_at(t);
    const Vec3 from = eye(at);
    // Глаза внутри противника (он прошёл сквозь игрока) — не попадание: луч
    // изнутри коробки задел бы её при любом взгляде.
    if (inside(e.head, from) || inside(e.body, from)) return std::nullopt;
    const Vec3 dir = direction(v);
    const double inf = std::numeric_limits<double>::infinity();
    const double to_head = ray_box(from, dir, e.head).value_or(inf);
    const double to_body = ray_box(from, dir, e.body).value_or(inf);
    const double nearest = std::min(to_head, to_body);
    if (!(nearest < scene_hit(scene_of(arena_), from, dir))) return std::nullopt;
    return PeekShot{.where = to_head <= to_body ? PeekHit::Head : PeekHit::Body,
                    .distance = nearest};
}

}  // namespace aim::core
