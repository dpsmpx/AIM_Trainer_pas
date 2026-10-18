#include "core/window_state.h"

#include <algorithm>

namespace aim::core {

namespace {

// Полоса сверху окна, которая должна быть видна: за неё окно тянут мышью.
constexpr int kGrabHeight = 32;
// Сколько полосы по ширине должно быть на мониторе.
constexpr int kGrabWidth = 100;

int overlap(int a1, int a2, int b1, int b2) {
    return std::max(0, std::min(a2, b2) - std::max(a1, b1));
}

}  // namespace

std::optional<Area> place_window(const Area& saved, std::span<const Area> displays, int min_w,
                                 int min_h) {
    if (saved.w <= 0 || saved.h <= 0) return std::nullopt;
    const int grab_h = std::min(saved.h, kGrabHeight);
    const int grab_w = std::min(saved.w, kGrabWidth);
    for (const Area& d : displays) {
        const bool seen = overlap(saved.x, saved.x + saved.w, d.x, d.x + d.w) >= grab_w &&
                          overlap(saved.y, saved.y + grab_h, d.y, d.y + d.h) >= grab_h;
        if (!seen) continue;
        Area placed = saved;
        placed.w = std::clamp(placed.w, std::min(min_w, d.w), d.w);
        placed.h = std::clamp(placed.h, std::min(min_h, d.h), d.h);
        placed.x = std::clamp(placed.x, d.x, d.x + d.w - placed.w);
        placed.y = std::clamp(placed.y, d.y, d.y + d.h - placed.h);
        return placed;
    }
    return std::nullopt;
}

}  // namespace aim::core
