#include "core/health_file.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <format>
#include <optional>

#include "core/runs.h"
#include "core/text.h"

namespace aim::core {

namespace {

constexpr std::size_t kSessionFields = 17;
constexpr std::size_t kProbeFields = 11;
constexpr double kMaxSleepHours = 24.0;

std::string_view flag(bool on) {
    return on ? "1" : "0";
}

std::optional<bool> parse_flag(std::string_view word) {
    if (word == "1") return true;
    if (word == "0") return false;
    return std::nullopt;
}

// Вещественное в границах [lo, hi]; иначе — пусто.
std::optional<double> parse_bounded(std::string_view text, double lo, double hi) {
    const std::optional<double> v = parse_real(text);
    if (!v || !std::isfinite(*v) || *v < lo || *v > hi) return std::nullopt;
    return v;
}

std::optional<HealthSession> parse_session(const std::vector<std::string_view>& f) {
    if (f.size() != kSessionFields) return std::nullopt;
    const std::optional<LocalTime> when = parse_when(f[1], f[2]);
    const std::optional<HealthProtocol> protocol = parse_protocol(f[3]);
    const std::optional<int> series = parse_int(f[4]);
    const std::optional<bool> complete = parse_flag(f[5]);
    const std::optional<double> slow = parse_bounded(f[6], 0.0, 100.0);
    const std::optional<bool> raw = parse_flag(f[7]);
    const std::optional<bool> focus = parse_flag(f[8]);
    const std::optional<bool> resized = parse_flag(f[9]);
    const std::optional<bool> surveyed = parse_flag(f[10]);
    if (!when || !protocol || !series || *series < 1 || !complete || !slow || !raw || !focus ||
        !resized || !surveyed)
        return std::nullopt;
    HealthSession s;
    s.when = *when;
    s.protocol = *protocol;
    s.series = *series;
    s.complete = *complete;
    s.slow_frames_pct = *slow;
    s.raw_input = *raw;
    s.focus_lost = *focus;
    s.resized = *resized;
    s.hardware = std::string(f[16]);
    if (!*surveyed) {
        // Без опроса его поля пусты.
        if (!std::all_of(f.begin() + 11, f.begin() + 16,
                         [](std::string_view v) { return v.empty(); }))
            return std::nullopt;
        return s;
    }
    HealthSurvey survey;
    if (!f[11].empty()) {
        survey.sleep_hours = parse_bounded(f[11], 0.0, kMaxSleepHours);
        if (!survey.sleep_hours) return std::nullopt;
    }
    if (!f[12].empty()) {
        survey.sleepiness = parse_int(f[12]);
        if (!survey.sleepiness || *survey.sleepiness < kSleepinessMin ||
            *survey.sleepiness > kSleepinessMax)
            return std::nullopt;
    }
    const std::optional<bool> caffeine = parse_flag(f[13]);
    const std::optional<bool> alcohol = parse_flag(f[14]);
    const std::optional<bool> unwell = parse_flag(f[15]);
    if (!caffeine || !alcohol || !unwell) return std::nullopt;
    survey.caffeine = *caffeine;
    survey.alcohol = *alcohol;
    survey.unwell = *unwell;
    s.survey = survey;
    return s;
}

std::optional<HealthProbe> parse_probe_line(const std::vector<std::string_view>& f) {
    if (f.size() != kProbeFields) return std::nullopt;
    const std::optional<ProbeKind> kind = parse_probe(f[1]);
    const std::optional<std::int64_t> signal = parse_i64(f[2]);
    const std::optional<std::int64_t> click = parse_i64(f[3]);
    // Реакции и вычеты — мс; таймаут — 30 000, с запасом на округление.
    constexpr double kMaxMs = 60'000.0;
    const std::optional<double> reaction = parse_bounded(f[4], 0.0, kMaxMs);
    const std::optional<double> net = parse_bounded(f[5], -kMaxMs, kMaxMs);
    const std::optional<double> display = parse_bounded(f[6], 0.0, kMaxMs);
    const std::optional<double> input = parse_bounded(f[7], 0.0, kMaxMs);
    const std::optional<double> correction = parse_bounded(f[8], 0.0, kMaxMs);
    const std::optional<MouseButton> button = parse_button(f[9]);
    const std::optional<bool> raw = parse_flag(f[10]);
    if (!kind || !signal || *signal < 0 || !click || *click < 0 || !reaction || !net || !display ||
        !input || !correction || !button || !raw)
        return std::nullopt;
    return HealthProbe{.kind = *kind,
                       .signal = static_cast<Nanoseconds>(*signal),
                       .click = static_cast<Nanoseconds>(*click),
                       .reaction_ms = *reaction,
                       .net_ms = *net,
                       .display_ms = *display,
                       .input_ms = *input,
                       .correction_ms = *correction,
                       .button = *button,
                       .raw = *raw};
}

}  // namespace

std::string health_file_name(int profile) {
    return std::format("profile{}_health.csv", profile);
}

std::string health_file_header(std::string_view newline) {
    return std::format("{}{}{}{}{}{}", kHealthVersionLine, newline, kHealthSessionHeader, newline,
                       kHealthProbeHeader, newline);
}

std::string health_session_text(const HealthSession& s, std::string_view newline) {
    const LocalTime& w = s.when;
    std::string survey = ",,,,";
    if (s.survey) {
        const HealthSurvey& q = *s.survey;
        survey = std::format("{},{},{},{},{}",
                             q.sleep_hours ? std::format("{}", *q.sleep_hours) : std::string(),
                             q.sleepiness ? std::format("{}", *q.sleepiness) : std::string(),
                             flag(q.caffeine), flag(q.alcohol), flag(q.unwell));
    }
    std::string out = std::format(
        "s,{:04}-{:02}-{:02},{:02}:{:02}:{:02},{},{},{},{},{},{},{},{},{},{}{}", w.year, w.month,
        w.day, w.hour, w.minute, w.second, protocol_word(s.protocol), s.series, flag(s.complete),
        s.slow_frames_pct, flag(s.raw_input), flag(s.focus_lost), flag(s.resized),
        flag(s.survey.has_value()), survey, clean_health_key(s.hardware), newline);
    for (const HealthProbe& p : s.probes)
        out += std::format("p,{},{},{},{},{},{},{},{},{},{}{}", probe_word(p.kind), p.signal,
                           p.click, p.reaction_ms, p.net_ms, p.display_ms, p.input_ms,
                           p.correction_ms, button_word(p.button), flag(p.raw), newline);
    return out;
}

HealthFile read_health(std::string_view text) {
    HealthFile file;
    const std::vector<std::string_view> lines = split_lines(text);
    if (lines.empty() || trim(lines.front()) != kHealthVersionLine) return file;
    file.known = true;
    std::optional<HealthSession> open;  // сессия, к которой идут пробы
    // Строки до следующей «s» уже в счёте пропущенных: испорчена сессия или
    // её проба.
    bool skipping = false;
    const auto close = [&] {
        if (open && !skipping) file.sessions.push_back(std::move(*open));
        open.reset();
        skipping = false;
    };
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::string_view line = trim(lines[i]);
        if (line.empty() || line.starts_with('#')) continue;
        const std::vector<std::string_view> f = split(line, ',');
        if (f.front() == "s") {
            close();
            open = parse_session(f);
            if (!open) {
                ++file.skipped;
                skipping = true;
            }
            continue;
        }
        if (skipping) continue;
        if (!open) {
            // Пробы без сессии в начале файла — одна пропущенная.
            ++file.skipped;
            skipping = true;
            continue;
        }
        const std::optional<HealthProbe> probe =
            f.front() == "p" ? parse_probe_line(f) : std::nullopt;
        if (!probe) {
            skipping = true;
            ++file.skipped;
            continue;
        }
        open->probes.push_back(*probe);
    }
    close();
    return file;
}

std::string clean_health_key(std::string_view key) {
    std::string out(key);
    std::ranges::replace_if(out, [](char c) { return c == ',' || c == '\n' || c == '\r'; }, ' ');
    return std::string(trim(out));
}

std::string_view protocol_word(HealthProtocol protocol) {
    return protocol == HealthProtocol::Long ? "10min" : "3min";
}

std::optional<HealthProtocol> parse_protocol(std::string_view word) {
    if (word == "3min") return HealthProtocol::Short;
    if (word == "10min") return HealthProtocol::Long;
    return std::nullopt;
}

std::string_view probe_word(ProbeKind kind) {
    switch (kind) {
        case ProbeKind::FalseStart: return "early";
        case ProbeKind::Timeout: return "timeout";
        case ProbeKind::Response: break;
    }
    return "response";
}

std::optional<ProbeKind> parse_probe(std::string_view word) {
    if (word == "response") return ProbeKind::Response;
    if (word == "early") return ProbeKind::FalseStart;
    if (word == "timeout") return ProbeKind::Timeout;
    return std::nullopt;
}

}  // namespace aim::core
