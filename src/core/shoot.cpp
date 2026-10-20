#include "core/shoot.h"

#include <algorithm>

#include "core/game.h"

namespace aim::core {

void Shoot::click(Nanoseconds t) {
    if (static_cast<int>(shots_.size()) >= kMaxShots) return;
    // Пока горит прежняя — та же вспышка: на видео их не различить.
    if (!shots_.empty() && t < shots_.back().click + kFlashTime) return;
    shots_.push_back({.click = t, .presented = std::nullopt, .display = std::nullopt});
}

bool Shoot::flash_lit(Nanoseconds now) const {
    return flash_number(now) > 0;
}

int Shoot::flash_number(Nanoseconds now) const {
    if (shots_.empty()) return 0;
    const Shot& last = shots_.back();
    return now >= last.click && now < last.click + kFlashTime ? static_cast<int>(shots_.size()) : 0;
}

void Shoot::frame_presented(Nanoseconds frame_time, Nanoseconds presented_at) {
    if (shots_.empty()) return;
    Shot& last = shots_.back();
    if (!last.presented && flash_lit(frame_time)) last.presented = presented_at;
}

bool Shoot::frame_displayed(const FrameDisplay& display) {
    for (Shot& s : shots_) {
        if (s.presented == display.presented_at && !s.display) {
            s.display = display_delay(display, {.top = 0, .bottom = static_cast<double>(field_.h)});
            return true;
        }
    }
    return false;
}

std::vector<std::optional<double>> Shoot::visible_ms(Nanoseconds input_delay) const {
    std::vector<std::optional<double>> out;
    out.reserve(shots_.size());
    for (const Shot& s : shots_) {
        if (!s.presented) {
            out.emplace_back(std::nullopt);
            continue;
        }
        const Nanoseconds before = *s.presented > s.click ? *s.presented - s.click : 0;
        out.emplace_back(to_ms(before + s.display.value_or(0) + input_delay));
    }
    return out;
}

std::optional<double> camera_correction(std::span<const std::optional<double>> visible,
                                        std::span<const int> frames, double fps) {
    std::vector<double> rest;
    for (std::size_t i = 0; i < visible.size() && i < frames.size(); ++i)
        if (const std::optional<double>& v = visible[i]; v && frames[i] > 0)
            rest.push_back(frames[i] * 1000.0 / fps - *v);
    if (static_cast<int>(rest.size()) < kMinShots) return std::nullopt;
    return std::max(median(rest), 0.0);
}

int frames_spread(std::span<const int> frames) {
    int lo = 0;
    int hi = 0;
    bool any = false;
    for (const int f : frames) {
        if (f <= 0) continue;
        lo = any ? std::min(lo, f) : f;
        hi = any ? std::max(hi, f) : f;
        any = true;
    }
    return hi - lo;
}

}  // namespace aim::core
