#pragma once

// Наборы оборудования игрока (D-89): поправка того, чего программа сама не
// видит, — обработки и отклика монитора и кнопки мыши. Она — сверх
// автоматического вычета D-75 (вывод кадра, опрос мыши): чистая реакция =
// измеренная − вывод − опрос − поправка, не меньше нуля. Наборы — на
// компьютере (aim_trainer.ini, core/profile_file.h), замер помнит набор и
// вычтенную поправку (core/runs.h).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/measure.h"
#include "core/runs.h"
#include "core/scenarios.h"
#include "core/time.h"

namespace aim::core {

/// Как получена поправка набора (D-89): ввод чисел из обзоров, съёмка
/// телефоном (core/shoot.h; поправка — общая, в monitor_ms) или вторая мышь
/// на экране (core/sensor.h; монитор — замер, мышь — из обзоров); фотодатчик
/// — следующим шагом ROADMAP.
enum class HardwareMethod : std::uint8_t { Numbers, Camera, Sensor };

/// Набор «монитор + мышь»: поправки в мс, способ и дата замера.
struct HardwareSet {
    std::string name;
    double monitor_ms = 0.0;  ///< обработка и отклик монитора
    double mouse_ms = 0.0;    ///< задержка щелчка мыши
    HardwareMethod method = HardwareMethod::Numbers;
    LocalTime date;

    friend bool operator==(const HardwareSet&, const HardwareSet&) = default;
};

/// Границы и шаг поправок, мс; наборов — не больше.
inline constexpr double kMaxMonitorMs = 100.0;
inline constexpr double kMaxMouseMs = 30.0;
inline constexpr double kHardwareStepMs = 0.5;
inline constexpr int kMaxHardwareSets = 8;

/// Поправка замера со стимулом stimulus: мышь — всегда, монитор — у
/// стимулов на экране (у звука, D-85, монитор не участвует).
[[nodiscard]] Nanoseconds correction(const HardwareSet& set, Stimulus stimulus);
/// Имя набора для файлов: как имя сценария (clean_name — без управляющих
/// знаков и пробелов по краям, до kMaxScenarioName знаков) и без запятых
/// (история — CSV).
[[nodiscard]] std::string clean_hardware_name(std::string_view name);
/// Поправка в границах и на шаге kHardwareStepMs; вне смысла — 0.
[[nodiscard]] double clamp_correction(double ms, double max_ms);

[[nodiscard]] std::string_view method_word(HardwareMethod m);
[[nodiscard]] std::optional<HardwareMethod> parse_method(std::string_view word);

}  // namespace aim::core
