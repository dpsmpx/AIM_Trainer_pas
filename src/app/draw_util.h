#pragma once

// Помощники отрисовки — одни на все экраны (AUD-47).

#include <format>
#include <string>

#include "core/lang.h"
#include "core/measure.h"
#include "core/records.h"
#include "core/rounding.h"

namespace aim::app {

/// Round образца — банковское округление: координаты, радиусы, прозрачность.
inline int round_int(double v) {
    return core::round_half_even(v);
}

/// Число с одним знаком после точки: точность, длительность.
inline std::string one_decimal(double v) {
    return std::format("{:.1f}", v);
}

/// Главная мера замера (D-38): у замеров реакции — медиана, мс; у стрейфа
/// (D-103) — доля удержания, %; у остальных — очки.
inline std::string primary_text(const core::MeasureOptions& options, double value) {
    switch (core::primary_of(options)) {
        case core::Primary::Reaction: return core::trf("{:.0f} мс", value);
        case core::Primary::Hold: return std::format("{} %", one_decimal(value));
        case core::Primary::Score: break;
    }
    return std::format("{:.0f}", value);
}

/// Имя главной меры — в подписи рекорда.
inline std::string_view primary_name(const core::MeasureOptions& options) {
    switch (core::primary_of(options)) {
        case core::Primary::Reaction: return core::tr("медиана");
        case core::Primary::Hold: return core::tr("удержание");
        case core::Primary::Score: break;
    }
    return core::tr("очки");
}

}  // namespace aim::app
