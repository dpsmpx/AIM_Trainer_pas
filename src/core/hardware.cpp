#include "core/hardware.h"

#include <algorithm>
#include <cmath>

namespace aim::core {

Nanoseconds correction(const HardwareSet& set, Stimulus stimulus) {
    const double ms_total = set.mouse_ms + (stimulus == Stimulus::Sound ? 0.0 : set.monitor_ms);
    return static_cast<Nanoseconds>(std::llround(std::max(ms_total, 0.0) * 1e6));
}

std::string clean_hardware_name(std::string_view name) {
    std::string out(name);
    std::ranges::replace(out, ',', ' ');
    return clean_name(out);
}

double clamp_correction(double ms, double max_ms) {
    if (!std::isfinite(ms)) return 0.0;
    return std::clamp(std::round(ms / kHardwareStepMs) * kHardwareStepMs, 0.0, max_ms);
}

std::string_view method_word(HardwareMethod m) {
    switch (m) {
        case HardwareMethod::Numbers: return "numbers";
        case HardwareMethod::Camera: return "camera";
        case HardwareMethod::Sensor: return "sensor";
    }
    return "numbers";
}

std::optional<HardwareMethod> parse_method(std::string_view word) {
    if (word == "numbers") return HardwareMethod::Numbers;
    if (word == "camera") return HardwareMethod::Camera;
    if (word == "sensor") return HardwareMethod::Sensor;
    return std::nullopt;
}

}  // namespace aim::core
