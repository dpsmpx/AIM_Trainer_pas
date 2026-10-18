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
                                 int min_h, Borders borders) {
    if (saved.w <= 0 || saved.h <= 0 || displays.empty()) return std::nullopt;
    const int grab_h = std::min(saved.h, kGrabHeight);
    const int grab_w = std::min(saved.w, kGrabWidth);
    const auto seen = [&](const Area& d) {
        return overlap(saved.x, saved.x + saved.w, d.x, d.x + d.w) >= grab_w &&
               overlap(saved.y, saved.y + grab_h, d.y, d.y + d.h) >= grab_h;
    };
    const auto it = std::find_if(displays.begin(), displays.end(), seen);
    const bool lost = it == displays.end();
    const Area& d = lost ? displays.front() : *it;
    // Область окна — внутри рабочей области без рамки: заголовок — на
    // мониторе, за него окно тянут.
    const Area inner{.x = d.x + borders.left,
                     .y = d.y + borders.top,
                     .w = std::max(1, d.w - borders.left - borders.right),
                     .h = std::max(1, d.h - borders.top - borders.bottom)};
    Area placed = saved;
    placed.w = std::clamp(placed.w, std::min(min_w, inner.w), inner.w);
    placed.h = std::clamp(placed.h, std::min(min_h, inner.h), inner.h);
    if (lost) {
        // Монитор окна отключён — по центру главного (D-53).
        placed.x = inner.x + (inner.w - placed.w) / 2;
        placed.y = inner.y + (inner.h - placed.h) / 2;
    }
    placed.x = std::clamp(placed.x, inner.x, inner.x + inner.w - placed.w);
    placed.y = std::clamp(placed.y, inner.y, inner.y + inner.h - placed.h);
    return placed;
}

}  // namespace aim::core
