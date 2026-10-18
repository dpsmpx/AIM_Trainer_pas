#include "core/peek.h"

#include <algorithm>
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

// Видимый край прохода на глубине z: прямая от глаз через задний угол стены.
double edge_at(double z) {
    return kGapHalf * z / kWallFar;
}

}  // namespace

View turned(View v, double dx, double dy, double sensitivity) {
    const double k = sensitivity * kDegreesPerCount;
    v.pitch = std::clamp(v.pitch - dy * k, -kMaxPitch, kMaxPitch);
    v.yaw = std::remainder(v.yaw + dx * k, 360.0);
    if (v.yaw <= -180.0) v.yaw += 360.0;
    return v;
}

Vec3 eye() {
    return {0.0, kEyeHeight, 0.0};
}

Vec3 direction(View v) {
    const double yaw = radians(v.yaw);
    const double pitch = radians(v.pitch);
    return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
}

View view_at(Vec3 p) {
    const Vec3 e = eye();
    const double dx = p.x - e.x;
    const double dy = p.y - e.y;
    const double dz = p.z - e.z;
    constexpr double kDegrees = 180.0 / std::numbers::pi;
    return {std::atan2(dx, dz) * kDegrees, std::atan2(dy, std::hypot(dx, dz)) * kDegrees};
}

Vec3 to_view(Vec3 p, View v) {
    const Vec3 e = eye();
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

std::optional<Vec2> project(Vec3 p, View v, Field f) {
    return project_view(to_view(p, v), f);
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

Enemy enemy_at(double x, double z) {
    return {.body = {{x - kBodyHalfWidth, 0.0, z - kBodyHalfDepth},
                     {x + kBodyHalfWidth, kBodyHeight, z + kBodyHalfDepth}},
            .head = {{x - kHeadHalf, kBodyHeight, z - kHeadHalf},
                     {x + kHeadHalf, kHeadTop, z + kHeadHalf}}};
}

Vec3 head_center(const Enemy& e) {
    return {(e.head.min.x + e.head.max.x) / 2, (e.head.min.y + e.head.max.y) / 2,
            (e.head.min.z + e.head.max.z) / 2};
}

Peek Peek::start(Nanoseconds start, Nanoseconds exposure, bool moving, Random& rng) {
    Peek p;
    p.side_ = rng.between(0, 1) == 0 ? -1 : 1;
    p.z_ = kEnemyNearZ + rng.unit() * (kEnemyFarZ - kEnemyNearZ);
    const double edge = edge_at(p.z_);
    // За стеной — целиком; на виду — целиком, на случайном шаге от края.
    p.hidden_x_ = p.side_ * (edge + kBodyHalfWidth + 0.3);
    p.out_x_ = p.side_ * (edge - kBodyHalfWidth - 0.1 - rng.unit() * 0.6);
    p.moving_ = moving;
    p.start_ = start;
    p.out_at_ = start + after(std::abs(p.hidden_x_ - p.out_x_) / kPeekSpeed);
    p.back_at_ = p.out_at_ + exposure;
    p.gone_at_ = p.back_at_ + after(std::abs(p.hidden_x_ - p.standing_x(p.back_at_)) / kPeekSpeed);
    return p;
}

double Peek::standing_x(Nanoseconds t) const {
    if (!moving_) return out_x_;
    // Ходит по проходу туда и обратно, сначала — к дальнему краю: путь «от
    // края к краю» развёрнут в прямую и сложен обратно.
    const double hi = edge_at(z_) - kBodyHalfWidth - 0.1;
    const double span = 2.0 * hi;
    if (span <= 0.0) return out_x_;
    const double walked = kStrafeSpeed * seconds(t > out_at_ ? t - out_at_ : 0);
    const double from_near = hi - side_ * out_x_;
    const double folded = std::fmod(from_near + walked, 2.0 * span);
    const double along = folded <= span ? folded : 2.0 * span - folded;
    return side_ * (hi - along);
}

double Peek::x_at(Nanoseconds t) const {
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

bool Peek::visible(Nanoseconds t, View v, Field f) const {
    const Enemy e = enemy_at(t);
    const Vec3 from = eye();
    const auto seen = [&](Vec3 p) {
        const std::optional<Vec2> s = project(p, v, f);
        if (!s || s->x < 0.0 || s->x > f.w || s->y < 0.0 || s->y > f.h) return false;
        const Vec3 to{p.x - from.x, p.y - from.y, p.z - from.z};
        const double d = length(to);
        const Vec3 dir{to.x / d, to.y / d, to.z / d};
        return std::none_of(kSceneBoxes.begin(), kSceneBoxes.end(), [&](const Box& b) {
            const std::optional<double> hit = ray_box(from, dir, b);
            return hit && *hit < d - 1e-6;
        });
    };
    const double z = e.body.min.z;
    for (const double x :
         {e.body.min.x + 0.02, (e.body.min.x + e.body.max.x) / 2, e.body.max.x - 0.02})
        for (const double y : {0.1, 0.7, kBodyHeight - 0.05})
            if (seen({x, y, z})) return true;
    return seen(
        {(e.head.min.x + e.head.max.x) / 2, (e.head.min.y + e.head.max.y) / 2, e.head.min.z});
}

PeekHit Peek::hit(Nanoseconds t, View v) const {
    const Enemy e = enemy_at(t);
    const Vec3 from = eye();
    const Vec3 dir = direction(v);
    double wall = std::numeric_limits<double>::infinity();
    for (const Box& b : kSceneBoxes)
        if (const std::optional<double> d = ray_box(from, dir, b)) wall = std::min(wall, *d);
    const std::optional<double> head = ray_box(from, dir, e.head);
    const std::optional<double> body = ray_box(from, dir, e.body);
    const double to_head = head.value_or(std::numeric_limits<double>::infinity());
    const double to_body = body.value_or(std::numeric_limits<double>::infinity());
    if (to_head < wall && to_head <= to_body) return PeekHit::Head;
    if (to_body < wall) return PeekHit::Body;
    return PeekHit::None;
}

}  // namespace aim::core
