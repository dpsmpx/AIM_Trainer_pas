#pragma once

// Числа правил замера — одно место для логики, отрисовки и тестов (AUD-22).
// Опции замера — core/measure.h (D-37).

#include "core/time.h"

namespace aim::core {

/// Полоса HUD внизу окна: цели в неё не заходят (Spawn и Update образца).
inline constexpr int kHudReserve = 60;
/// Место сверху под подсказку «ЛКМ/ПКМ» у кнопок по цвету цели.
inline constexpr int kDualTopReserve = 50;

/// Масштаб цели: пик радиуса — «Размер круга» × масштаб; меньше — больше очков.
inline constexpr double kMinSizeFactor = 0.65;
inline constexpr double kMaxSizeFactor = 1.35;
/// Новая цель — не ближе двух своих радиусов к прежней; столько попыток.
inline constexpr int kSpawnAttempts = 100;

/// Доля бомб среди целей — кроме первой цели замера и наведения.
inline constexpr double kBombChance = 0.15;

/// Очки за попадание: round(13 / масштаб × множитель серии).
inline constexpr double kBasePoints = 13.0;
/// Множитель серии: ×1,5 с 5 попаданий подряд, ×2 — с 10.
inline constexpr int kComboTier1 = 5;
inline constexpr int kComboTier2 = 10;
inline constexpr double kComboMult1 = 1.5;
inline constexpr double kComboMult2 = 2.0;

/// Точность попадания, с которой оно «в яблочко»: достижение 1.
inline constexpr double kPreciseHit = 0.95;

/// Наведение (D-21, D-63): наводка до засчитывания — доля жизни цели, но
/// не дольше kTrackingHold; движение: скорость цели, px/с.
inline constexpr Nanoseconds kTrackingHold = ms(900);
inline constexpr double kTrackingHoldShare = 0.6;
inline constexpr int kTrackingMinSpeed = 60;
inline constexpr int kTrackingMaxSpeed = 119;

/// Ускорение (D-57): каждые kSpeedupHits попаданий и засчитываний — ступень:
/// жизнь новых целей ×kSpeedupLifetime, но не меньше kSpeedupMinLifetime,
/// скорость движения ×kSpeedupSpeed.
inline constexpr int kSpeedupHits = 10;
inline constexpr double kSpeedupLifetime = 0.9;
inline constexpr double kSpeedupSpeed = 1.1;
inline constexpr Nanoseconds kSpeedupMinLifetime = ms(300);

/// Тепловая карта промахов на экране Game Over: столбцы и строки.
inline constexpr int kHeatmapCols = 20;
inline constexpr int kHeatmapRows = 15;

/// Порог выстрелов для мер точности и реакции в рекордах и для «Снайпера»
/// (D-13).
inline constexpr int kRecordMinShots = 20;

}  // namespace aim::core
