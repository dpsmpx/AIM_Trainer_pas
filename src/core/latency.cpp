#include "core/latency.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <utility>
#include <vector>

namespace aim::core {

Nanoseconds lit_at(const FrameDisplay& display, Rows rows) {
    const Scanout& scan = display.scan;
    if (!scan.known()) return display.out_at;
    double top = display.row_offset + rows.top * display.row_scale;
    double bottom = display.row_offset + rows.bottom * display.row_scale;
    if (bottom < top) std::swap(top, bottom);
    const auto active = static_cast<double>(scan.active_rows);
    if (bottom < 0.0 || top >= active) return display.out_at;
    top = std::max(top, 0.0);
    bottom = std::min(bottom, active);
    // Луч в out_at — строк от начала обновления; разность по модулю 2^64:
    // out_at раньше vblank — меньше нуля.
    const auto period = static_cast<std::int64_t>(scan.period);
    std::int64_t since = static_cast<std::int64_t>(display.out_at - scan.vblank) % period;
    if (since < 0) since += period;
    const double line = static_cast<double>(scan.period) / scan.total_rows;
    const double beam = static_cast<double>(since) / line;
    if (beam >= top && beam <= bottom) return display.out_at;
    // Луч выше стимула — дойдёт в этом обновлении, ниже — в следующем.
    const double wait = beam < top ? top - beam : scan.total_rows - beam + top;
    return display.out_at + static_cast<Nanoseconds>(std::floor(wait * line));
}

Nanoseconds display_delay(const FrameDisplay& display, Rows rows) {
    const Nanoseconds lit = lit_at(display, rows);
    return lit > display.presented_at ? lit - display.presented_at : 0;
}

std::optional<Nanoseconds> polling_period(std::span<const Nanoseconds> intervals) {
    std::vector<Nanoseconds> short_gaps;
    short_gaps.reserve(intervals.size());
    for (const Nanoseconds gap : intervals)
        if (gap > 0 && gap <= kMaxPollingGap) short_gaps.push_back(gap);
    if (short_gaps.size() < kMinPollingSamples) return std::nullopt;
    const auto nth = short_gaps.begin() + static_cast<std::ptrdiff_t>(short_gaps.size() / 10);
    std::nth_element(short_gaps.begin(), nth, short_gaps.end());
    // Наибольший стандартный период не длиннее 1,3 процентиля: дрожание
    // потока укорачивает промежутки, а при сомнении период — меньше (D-75).
    const double limit = static_cast<double>(*nth) * 1.3;
    Nanoseconds period = kMinPollingPeriod;
    for (Nanoseconds p = kMinPollingPeriod; p <= kMaxPollingPeriod; p *= 2)
        if (static_cast<double>(p) <= limit) period = p;
    return period;
}

std::string describe_deduction(double display_ms, int display_hits, int hits, double input_ms,
                               bool sound) {
    // Журнал и отладочный заголовок — не переводится.
    return std::format("вычет: вывод {} {:.2f} мс (у {} из {} реакций), опрос мыши {:.2f} мс",
                       sound ? "звука" : "кадра", display_ms, display_hits, hits, input_ms);
}

}  // namespace aim::core
