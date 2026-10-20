#include "core/tone.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

namespace aim::core {

std::vector<float> tone(Beep beep, int sample_rate, float volume) {
    const auto count =
        static_cast<std::size_t>(std::max(0, sample_rate) * std::max(0, beep.duration_ms) / 1000);
    std::vector<float> samples(count);
    const auto fade = static_cast<std::size_t>(sample_rate / 500);  // 2 мс
    const double step = 2.0 * std::numbers::pi * beep.frequency_hz / sample_rate;
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t edge = std::min(i, count - 1 - i);
        const double envelope =
            fade > 0 && edge < fade ? static_cast<double>(edge) / static_cast<double>(fade) : 1.0;
        samples[i] =
            static_cast<float>(volume * envelope * std::sin(step * static_cast<double>(i)));
    }
    return samples;
}

std::vector<float> stereo(const std::vector<float>& mono, double pan) {
    // Посередине каналы — как моно; к краю — дальний тише до нуля, ближний
    // — как моно.
    const double p = std::clamp(pan, -1.0, 1.0);
    const auto left = static_cast<float>(std::min(1.0, 1.0 - p));
    const auto right = static_cast<float>(std::min(1.0, 1.0 + p));
    std::vector<float> out;
    out.reserve(mono.size() * 2);
    for (const float s : mono) {
        out.push_back(s * left);
        out.push_back(s * right);
    }
    return out;
}

std::vector<float> footsteps(int sample_rate, float volume) {
    const int rate = std::max(0, sample_rate);
    const auto step = static_cast<std::size_t>(rate * kFootstepMs / 1000);
    const auto gap = static_cast<std::size_t>(rate * kFootstepGapMs / 1000);
    std::vector<float> samples(gap * (kFootsteps - 1) + step, 0.0F);
    // Линейный конгруэнтный генератор (Numerical Recipes): шум одинаков
    // везде; низкие частоты — сглаживанием, удар — затуханием.
    std::uint32_t state = 0x2545F491U;
    double smooth = 0.0;
    for (int k = 0; k < kFootsteps; ++k) {
        for (std::size_t i = 0; i < step; ++i) {
            state = state * 1664525U + 1013904223U;
            const double white = static_cast<double>(state >> 8) / 8388608.0 - 1.0;
            smooth += (white - smooth) * 0.15;
            const double decay =
                std::exp(-6.0 * static_cast<double>(i) / static_cast<double>(step));
            const double v = std::clamp(volume * 3.0 * smooth * decay, -1.0, 1.0);
            samples[static_cast<std::size_t>(k) * gap + i] = static_cast<float>(v);
        }
    }
    return samples;
}

}  // namespace aim::core
