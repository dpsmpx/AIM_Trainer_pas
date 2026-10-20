#include "core/sensor.h"

#include <algorithm>

#include "core/game.h"

namespace aim::core {

Rect sensor_square(Field field) {
    const int x = (field.w - kSensorSquare) / 2;
    const int y = (field.h - kSensorSquare) / 2;
    return {x, y, x + kSensorSquare, y + kSensorSquare};
}

void Sensor::report(const RawReport& r) {
    if (step_ == SensorStep::Choose) {
        // Мышь-датчик — та, чью кнопку нажали.
        if (!r.pressed) return;
        device_ = r.device;
        step_ = SensorStep::Poll;
        return;
    }
    if (r.device != device_ || (r.dx == 0 && r.dy == 0)) return;
    if (step_ == SensorStep::Poll) {
        // Промежутки отчётов движения — период опроса датчика (D-75).
        if (last_motion_ && r.time > *last_motion_) gaps_.push_back(r.time - *last_motion_);
        period_ = polling_period(gaps_);
        if (period_) step_ = SensorStep::Place;
    } else if (step_ == SensorStep::Flips) {
        // Смены и отчёты сопоставляются, когда известны показы (seen_at):
        // отчёт приходит раньше, чем программа узнаёт показ следующей смены.
        motions_.push_back(r.time);
    }
    last_motion_ = r.time;
}

void Sensor::begin(Nanoseconds now) {
    if (step_ != SensorStep::Place) return;
    step_ = SensorStep::Flips;
    Nanoseconds at = now + kSensorStartDelay;
    const auto lo = static_cast<int>(kSensorMinGap / ms(1));
    const auto hi = static_cast<int>(kSensorMaxGap / ms(1));
    for (int i = 0; i < kSensorFlips; ++i) {
        flips_.push_back({.at = at, .presented = std::nullopt, .display = std::nullopt});
        at += ms(static_cast<std::uint64_t>(rng_->between(lo, hi)));
    }
}

void Sensor::update(Nanoseconds now) {
    if (step_ == SensorStep::Flips && !flips_.empty() &&
        now > flips_.back().at + kSensorMaxGap + kSensorTimeout)
        step_ = SensorStep::Done;
}

int Sensor::flips_done(Nanoseconds now) const {
    return static_cast<int>(std::count_if(flips_.begin(), flips_.end(),
                                          [&](const SensorFlip& f) { return f.at <= now; }));
}

bool Sensor::shifted(Nanoseconds now) const {
    return flips_done(now) % 2 == 1;
}

void Sensor::frame_presented(Nanoseconds frame_time, Nanoseconds presented_at) {
    // Кадр несёт все смены до своего времени; показ — у ещё не показанных.
    for (SensorFlip& f : flips_)
        if (!f.presented && f.at <= frame_time) f.presented = presented_at;
}

bool Sensor::frame_displayed(const FrameDisplay& display) {
    const Rect square = sensor_square(field_);
    bool used = false;
    for (SensorFlip& f : flips_) {
        if (f.presented == display.presented_at && !f.display) {
            f.display = display_delay(display, {.top = static_cast<double>(square.y1),
                                                .bottom = static_cast<double>(square.y2)});
            used = true;
        }
    }
    return used;
}

std::optional<Nanoseconds> Sensor::seen_at(const SensorFlip& flip) const {
    if (!flip.presented) return std::nullopt;
    const Nanoseconds shown = *flip.presented;
    std::optional<Nanoseconds> first;
    for (const Nanoseconds t : motions_) {
        // Отчёт перед показом — мышь двигалась: смена не в счёт.
        if (t <= shown && t + kSensorQuiet > shown) return std::nullopt;
        if (t > shown && t - shown <= kSensorTimeout && (!first || t < *first)) first = t;
    }
    return first;
}

int Sensor::seen() const {
    return static_cast<int>(std::count_if(
        flips_.begin(), flips_.end(), [&](const SensorFlip& f) { return seen_at(f).has_value(); }));
}

std::optional<double> Sensor::correction_ms() const {
    if (!period_ || seen() < kSensorMinSeen) return std::nullopt;
    std::vector<double> rest;
    for (const SensorFlip& f : flips_) {
        const std::optional<Nanoseconds> seen = seen_at(f);
        if (!seen || !f.presented) continue;
        const Nanoseconds after = *seen - *f.presented;
        rest.push_back(to_ms(after) - to_ms(f.display.value_or(0)) -
                       to_ms(polling_delay(*period_)));
    }
    return std::max(median(rest), 0.0);
}

}  // namespace aim::core
