#pragma once

// Звуки образца — тоны Console.Beep (archive/pascal/AIM_Trainer.pas:
// PlayHitSound, PlayMissSound, PlayGameOverSound; archive/pascal/ARCHITECTURE.md, §10).
// Здесь — только отсчёты тона; играет их platform/sound.h, не задерживая
// кадр (AUD-06).

#include <vector>

namespace aim::core {

struct Beep {
    int frequency_hz = 0;
    int duration_ms = 0;
};

inline constexpr Beep kHitBeep{1000, 30};
inline constexpr Beep kMissBeep{300, 40};
inline constexpr Beep kGameOverBeep{200, 220};
/// Тон сигнала замера на звук (D-85).
inline constexpr Beep kSignalBeep{1000, 200};

/// Тон: синус частоты beep.frequency_hz, beep.duration_ms миллисекунд при
/// sample_rate отсчётов в секунду, моно; громкость volume (0…1). Края —
/// плавные по 2 мс, без щелчка.
std::vector<float> tone(Beep beep, int sample_rate, float volume);

/// Стерео из моно: левый и правый отсчёты по очереди; панорама pan (−1 —
/// слева, 0 — посередине, +1 — справа): ближний канал — как моно, дальний —
/// тише, у края — тишина; посередине оба — как моно (тон слышен, как был).
std::vector<float> stereo(const std::vector<float>& mono, double pan = 0.0);

/// Шаги противника перед выходом (D-86): kFootsteps глухих ударов шума через
/// kFootstepGapMs, каждый — kFootstepMs с затуханием; моно, громкость
/// volume. Шум — свой простой генератор: одни отсчёты на всех системах.
inline constexpr int kFootsteps = 3;
inline constexpr int kFootstepGapMs = 220;
inline constexpr int kFootstepMs = 60;
std::vector<float> footsteps(int sample_rate, float volume);

}  // namespace aim::core
