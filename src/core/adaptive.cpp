#include "core/adaptive.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/text.h"

namespace aim::core {

namespace {

// Самое трудное значение опции: меньше цель, короче жизнь, больше целей,
// меньше жизней, дальше противник, быстрее перебежка.
int hardest(AdaptOption o) {
    const AdaptLimits l = adapt_limits(o);
    switch (o) {
        case AdaptOption::Size:
        case AdaptOption::Lifetime:
        case AdaptOption::Lives: return l.min;
        case AdaptOption::Targets:
        case AdaptOption::Range:
        case AdaptOption::Dash: return l.max;
    }
    return l.max;
}

// Значение опции o в options.
int value_in(AdaptOption o, const MeasureOptions& options) {
    switch (o) {
        case AdaptOption::Size: return options.target_size;
        case AdaptOption::Lifetime: return options.lifetime_ms;
        case AdaptOption::Targets: return options.targets;
        case AdaptOption::Lives: return options.lives;
        case AdaptOption::Range: return static_cast<int>(options.range);
        case AdaptOption::Dash: return static_cast<int>(options.dash);
    }
    return 0;
}

// Значение к шагу опции и в её границах.
int snapped(AdaptOption o, double v) {
    const AdaptLimits l = adapt_limits(o);
    const double steps = std::round((v - l.min) / l.step);
    return std::clamp(l.min + static_cast<int>(steps) * l.step, l.min, l.max);
}

}  // namespace

bool adapt_applies(AdaptOption o, const MeasureOptions& m) {
    return option_applies(m, adapt_row(o)) &&
           (o != AdaptOption::Lives || m.ending == Ending::Lives);
}

std::string_view adapt_key(AdaptOption o) {
    switch (o) {
        case AdaptOption::Size: return "size";
        case AdaptOption::Lifetime: return "lifetime_ms";
        case AdaptOption::Targets: return "targets";
        case AdaptOption::Lives: return "lives";
        case AdaptOption::Range: return "range";
        case AdaptOption::Dash: return "dash";
    }
    return "size";
}

std::optional<AdaptOption> parse_adapt_key(std::string_view key) {
    for (int i = 0; i < kAdaptOptions; ++i) {
        const auto o = static_cast<AdaptOption>(i);
        if (adapt_key(o) == key) return o;
    }
    return std::nullopt;
}

OptionRow adapt_row(AdaptOption o) {
    switch (o) {
        case AdaptOption::Size: return OptionRow::Size;
        case AdaptOption::Lifetime: return OptionRow::Lifetime;
        case AdaptOption::Targets: return OptionRow::Targets;
        case AdaptOption::Lives: return OptionRow::Amount;
        case AdaptOption::Range: return OptionRow::Range;
        case AdaptOption::Dash: return OptionRow::Dash;
    }
    return OptionRow::Size;
}

AdaptLimits adapt_limits(AdaptOption o) {
    switch (o) {
        case AdaptOption::Size:
            return {.min = kMinTargetSize, .max = kMaxTargetSize, .step = kTargetSizeStep};
        case AdaptOption::Lifetime:
            return {.min = kMinLifetimeMs, .max = kMaxLifetimeMs, .step = kLifetimeStepMs};
        case AdaptOption::Targets: return {.min = kMinTargets, .max = kMaxTargets, .step = 1};
        case AdaptOption::Lives: return {.min = kMinLives, .max = kMaxLives, .step = 1};
        case AdaptOption::Range:
            return {.min = static_cast<int>(Range::Near),
                    .max = static_cast<int>(Range::Far),
                    .step = 1};
        case AdaptOption::Dash:
            return {.min = static_cast<int>(Dash::None),
                    .max = static_cast<int>(Dash::Knife),
                    .step = 1};
    }
    return {};
}

Adaptation default_adaptation(AdaptOption o, const MeasureOptions& options) {
    const AdaptLimits l = adapt_limits(o);
    const int hard = hardest(o);
    int easy = snapped(o, value_in(o, options));
    // Опция уже на трудном краю — лёгкая ступень на другом.
    if (easy == hard) easy = hard == l.min ? l.max : l.min;
    return {.option = o, .easy = easy, .hard = hard, .steps = kDefaultAdaptSteps};
}

void step_adapt_end(Adaptation& a, bool hard, int delta) {
    if (!a.option || delta == 0) return;
    const AdaptLimits l = adapt_limits(*a.option);
    int& end = hard ? a.hard : a.easy;
    const int other = hard ? a.easy : a.hard;
    int next = std::clamp(end + delta * l.step, l.min, l.max);
    if (next == other) {
        const int beyond = next + (delta > 0 ? l.step : -l.step);
        if (beyond < l.min || beyond > l.max) return;
        next = beyond;
    }
    end = next;
    step_adapt_steps(a, 0);
}

void step_adapt_steps(Adaptation& a, int delta) {
    if (!a.option) return;
    const int distinct = std::abs(a.hard - a.easy) / adapt_limits(*a.option).step + 1;
    const int top = std::max(std::min(kMaxAdaptSteps, distinct), kMinAdaptSteps);
    a.steps = std::clamp(a.steps + delta, kMinAdaptSteps, top);
}

int adapt_value(const Adaptation& a, int step) {
    if (!a.option) return 0;
    const int s = std::clamp(step, 1, std::max(a.steps, 1));
    if (a.steps <= 1) return a.easy;
    const double share = static_cast<double>(s - 1) / static_cast<double>(a.steps - 1);
    return snapped(*a.option, a.easy + (a.hard - a.easy) * share);
}

MeasureOptions at_step(MeasureOptions options, const Adaptation& a, int step) {
    if (!a.option) return options;
    const int v = adapt_value(a, step);
    switch (*a.option) {
        case AdaptOption::Size: options.target_size = v; break;
        case AdaptOption::Lifetime: options.lifetime_ms = v; break;
        case AdaptOption::Targets: options.targets = v; break;
        case AdaptOption::Lives: options.lives = v; break;
        case AdaptOption::Range: options.range = static_cast<Range>(v); break;
        case AdaptOption::Dash: options.dash = static_cast<Dash>(v); break;
    }
    return options;
}

int reset_out_of_range(Adaptation& a) {
    if (!a.option) return 0;
    int reset = 0;
    const AdaptLimits l = adapt_limits(*a.option);
    for (int* v : {&a.easy, &a.hard}) {
        const int fixed = snapped(*a.option, *v);
        if (fixed != *v) {
            *v = fixed;
            ++reset;
        }
    }
    if (a.steps < kMinAdaptSteps || a.steps > kMaxAdaptSteps) {
        a.steps = kDefaultAdaptSteps;
        ++reset;
    }
    // Ступеней больше, чем различных значений между краями, — лишние
    // повторяли бы значения.
    const int distinct = std::abs(a.hard - a.easy) / l.step + 1;
    if (a.steps > distinct) {
        a.steps = std::max(distinct, kMinAdaptSteps);
        ++reset;
    }
    if (a.easy == a.hard) {
        a = {};
        ++reset;
    }
    return reset;
}

std::string adapt_word(AdaptOption o, int value) {
    switch (o) {
        case AdaptOption::Range: return std::string(range_word(static_cast<Range>(value)));
        case AdaptOption::Dash: return std::string(dash_word(static_cast<Dash>(value)));
        case AdaptOption::Size:
        case AdaptOption::Lifetime:
        case AdaptOption::Targets:
        case AdaptOption::Lives: break;
    }
    return std::to_string(value);
}

std::optional<int> parse_adapt_value(AdaptOption o, std::string_view word) {
    switch (o) {
        case AdaptOption::Range: {
            const std::optional<Range> r = parse_range(word);
            if (!r || *r == Range::Any) return std::nullopt;
            return static_cast<int>(*r);
        }
        case AdaptOption::Dash: {
            const std::optional<Dash> d = parse_dash(word);
            if (!d) return std::nullopt;
            return static_cast<int>(*d);
        }
        case AdaptOption::Size:
        case AdaptOption::Lifetime:
        case AdaptOption::Targets:
        case AdaptOption::Lives: break;
    }
    return parse_int(word);
}

std::string adapt_rule_key(const Adaptation& a) {
    if (!a.option) return {};
    return std::format("{}:{}:{}:{}", adapt_key(*a.option), adapt_word(*a.option, a.easy),
                       adapt_word(*a.option, a.hard), a.steps);
}

void adapt_sync(AdaptState& s, const Adaptation& a) {
    const std::string rule = adapt_rule_key(a);
    if (s.rule != rule) s = {.step = 1, .streak = 0, .best = 0, .rule = rule};
    const int steps = std::max(a.steps, 1);
    s.step = std::clamp(s.step, 1, steps);
    s.best = std::clamp(s.best, 0, steps);
    s.streak = std::clamp(s.streak, 0, kAdaptSuccessesUp - 1);
}

void adapt_after(AdaptState& s, const Adaptation& a, bool success) {
    adapt_sync(s, a);
    if (!success) {
        s.step = std::max(s.step - 1, 1);
        s.streak = 0;
        return;
    }
    s.best = std::max(s.best, s.step);
    if (++s.streak < kAdaptSuccessesUp) return;
    s.streak = 0;
    s.step = std::min(s.step + 1, std::max(a.steps, 1));
}

}  // namespace aim::core
