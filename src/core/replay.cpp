#include "core/replay.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <format>
#include <system_error>
#include <utility>

#include "core/peek.h"
#include "core/text.h"

namespace aim::core {

namespace {

constexpr std::array<std::string_view, 5> kButtonWords{"left", "middle", "right", "x1", "x2"};

std::string_view button_word(MouseButton b) {
    return kButtonWords.at(static_cast<std::size_t>(b));
}

std::optional<MouseButton> parse_button(std::string_view word) {
    for (std::size_t i = 0; i < kButtonWords.size(); ++i)
        if (kButtonWords.at(i) == word) return static_cast<MouseButton>(i);
    return std::nullopt;
}

std::optional<std::int64_t> parse_i64(std::string_view text) {
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size())
        return std::nullopt;
    return value;
}

// Строка вывода кадра (D-75): d,кадр,показ,вывод,обновление,период,строк,
// видимых,сдвиг строк,масштаб строк; не она — пусто.
std::optional<ReplayDisplay> parse_display(const std::vector<std::string_view>& f) {
    if (f.size() != 10 || f[0] != "d") return std::nullopt;
    const auto presented = parse_i64(f[2]);
    const auto out = parse_i64(f[3]);
    const auto vblank = parse_i64(f[4]);
    const auto period = parse_i64(f[5]);
    const auto total = parse_int(f[6]);
    const auto active = parse_int(f[7]);
    const auto offset = parse_real(f[8]);
    const auto scale = parse_real(f[9]);
    if (!presented || !out || !vblank || !period || !total || !active || !offset || !scale ||
        *period < 0 || *total < 0 || *active < 0 || *out < *presented)
        return std::nullopt;
    return ReplayDisplay{.presented = *presented,
                         .out = *out,
                         .vblank = *vblank,
                         .period = *period,
                         .total_rows = *total,
                         .active_rows = *active,
                         .row_offset = *offset,
                         .row_scale = *scale};
}

// Строка шага; не шаг — пусто. Клавиши — не больше max_walk.
std::optional<ReplayStep> parse_step(std::string_view line, int max_walk) {
    const std::vector<std::string_view> f = split(line, ',');
    if (f.size() < 3) return std::nullopt;
    ReplayStep step;
    const std::optional<std::int64_t> at = parse_i64(f[1]);
    if (!at) return std::nullopt;
    step.at = *at;
    if (f[0] == "u" && (f.size() == 4 || f.size() == 5)) {
        const auto x = parse_real(f[2]);
        const auto y = parse_real(f[3]);
        if (!x || !y) return std::nullopt;
        step.kind = ReplayStepKind::Update;
        step.time = step.at;
        step.point = {*x, *y};
        // Клавиши хода 3D — пятым полем, когда нажаты (D-60); присед и
        // прыжок — с версии 6 (D-68).
        if (f.size() == 5) {
            const std::optional<int> walk = parse_int(f[4]);
            if (!walk || *walk < 1 || *walk > max_walk) return std::nullopt;
            step.walk = static_cast<std::uint8_t>(*walk);
        }
        return step;
    }
    const std::optional<std::int64_t> time = parse_i64(f[2]);
    if (!time) return std::nullopt;
    step.time = *time;
    if (f[0] == "p" && f.size() == 3) {
        step.kind = ReplayStepKind::Shown;
        return step;
    }
    if (f[0] == "a" && f.size() == 3) {
        step.kind = ReplayStepKind::Tone;
        return step;
    }
    if (f[0] == "o" && f.size() == 4) {
        // Вывод тона (D-85) — не раньше подачи.
        const std::optional<std::int64_t> until = parse_i64(f[3]);
        if (!until || *until < step.time) return std::nullopt;
        step.kind = ReplayStepKind::ToneOut;
        step.until = *until;
        return step;
    }
    if (f[0] == "c" && f.size() == 6) {
        const auto button = parse_button(f[3]);
        const auto x = parse_real(f[4]);
        const auto y = parse_real(f[5]);
        if (!button || !x || !y) return std::nullopt;
        step.kind = ReplayStepKind::Click;
        step.button = *button;
        step.point = {*x, *y};
        return step;
    }
    if (f[0] == "e" && f.size() == 4) {
        const auto reason = parse_end(f[3]);
        if (!reason) return std::nullopt;
        step.kind = ReplayStepKind::Finish;
        step.reason = *reason;
        return step;
    }
    return std::nullopt;
}

}  // namespace

std::string replay_file_name(int profile, const MeasureOptions& options) {
    std::string key = options_key(options);
    std::replace(key.begin(), key.end(), ';', '_');
    return std::format("profile{}_{}.replay", profile, key);
}

bool is_replay_file(std::string_view name) {
    if (!name.starts_with("profile") || !name.ends_with(".replay")) return false;
    const std::string_view rest = name.substr(7);
    const std::size_t sep = rest.find('_');
    if (sep == 0 || sep == std::string_view::npos) return false;
    return std::all_of(rest.begin(), rest.begin() + static_cast<std::ptrdiff_t>(sep),
                       [](char c) { return c >= '0' && c <= '9'; });
}

std::string write_replay(const Replay& replay, std::string_view newline) {
    std::string out;
    const auto line = [&](std::string_view text) {
        out += text;
        out += newline;
    };
    line(kReplayVersionLine);
    line(kRunsHeader);
    line(run_line(replay.run));
    // Вещественные — кратчайшей записью, которая читается в то же число:
    // курсор и точки щелчков повторяются точно.
    std::size_t display = 0;
    for (const ReplayStep& s : replay.steps) {
        switch (s.kind) {
            case ReplayStepKind::Click:
                line(std::format("c,{},{},{},{},{}", s.at, s.time, button_word(s.button), s.point.x,
                                 s.point.y));
                break;
            case ReplayStepKind::Update:
                if (s.walk != 0) {
                    line(std::format("u,{},{},{},{}", s.at, s.point.x, s.point.y, s.walk));
                } else {
                    line(std::format("u,{},{},{}", s.at, s.point.x, s.point.y));
                }
                break;
            case ReplayStepKind::Shown: line(std::format("p,{},{}", s.at, s.time)); break;
            case ReplayStepKind::Tone: line(std::format("a,{},{}", s.at, s.time)); break;
            case ReplayStepKind::ToneOut:
                line(std::format("o,{},{},{}", s.at, s.time, s.until));
                break;
            case ReplayStepKind::Finish:
                line(std::format("e,{},{},{}", s.at, s.time, end_word(s.reason)));
                break;
            case ReplayStepKind::Displayed: {
                // Шаг без своего вывода — испорченная запись: не пишется.
                if (display >= replay.displays.size()) break;
                const ReplayDisplay& d = replay.displays[display++];
                line(std::format("d,{},{},{},{},{},{},{},{},{}", s.at, d.presented, d.out, d.vblank,
                                 d.period, d.total_rows, d.active_rows, d.row_offset, d.row_scale));
                break;
            }
        }
    }
    return out;
}

std::optional<Replay> read_replay(std::string_view text) {
    const std::vector<std::string_view> lines = split_lines(text);
    if (lines.size() < 3) return std::nullopt;
    // Версии 7 и 8 — те же шаги, что у 6, строка замера — с префайром и
    // признаками 3D (D-66, D-67, D-86).
    const bool v6 = ((lines[0] == kReplayVersionLine || lines[0] == kReplayVersionLineV7) &&
                     lines[1] == kRunsHeader) ||
                    (lines[0] == kReplayVersionLineV6 && lines[1] == kRunsHeaderV6);
    const bool v5 = lines[0] == kReplayVersionLineV5 && lines[1] == kRunsHeaderV5;
    const bool v4 = lines[0] == kReplayVersionLineV4 && lines[1] == kRunsHeaderV4;
    const bool v3 = lines[0] == kReplayVersionLineV3 && lines[1] == kRunsHeaderV3;
    const bool v2 = lines[0] == kReplayVersionLineV2 && lines[1] == kRunsHeaderV2;
    const bool v1 = lines[0] == kReplayVersionLineV1 && lines[1] == kRunsHeaderV1;
    if (!v1 && !v2 && !v3 && !v4 && !v5 && !v6) return std::nullopt;
    std::optional<RunRecord> run = parse_run_line(lines[2]);
    if (!run) return std::nullopt;
    Replay replay{.run = std::move(*run), .steps = {}, .displays = {}};
    replay.steps.reserve(lines.size() - 3);
    for (std::size_t i = 3; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        if (lines[i].starts_with("d,")) {
            // Вывод кадра — с версии 5 (D-75).
            const std::vector<std::string_view> f = split(lines[i], ',');
            const std::optional<ReplayDisplay> d = parse_display(f);
            const std::optional<std::int64_t> at = parse_i64(f.size() > 1 ? f[1] : "");
            if ((!v5 && !v6) || !d || !at) return std::nullopt;
            replay.steps.push_back(
                {.kind = ReplayStepKind::Displayed, .at = *at, .time = d->presented, .point = {}});
            replay.displays.push_back(*d);
            continue;
        }
        std::optional<ReplayStep> step = parse_step(lines[i], v6 ? kWalkKeys : kWalkMoves);
        // Тон и его вывод — с версии 6 (D-85).
        if (!step ||
            ((step->kind == ReplayStepKind::Tone || step->kind == ReplayStepKind::ToneOut) && !v6))
            return std::nullopt;
        replay.steps.push_back(*step);
    }
    return replay;
}

ReplayRecorder::ReplayRecorder(const MeasureOptions& options, std::uint64_t seed, Nanoseconds start)
    : replay_(std::make_shared<Replay>()), start_(start) {
    replay_->run.summary.options = normalized(options);
    replay_->run.summary.seed = seed;
}

std::int64_t ReplayRecorder::offset(Nanoseconds t) const {
    // Разность по модулю 2^64: щелчок до начала — меньше нуля.
    return static_cast<std::int64_t>(t - start_);
}

void ReplayRecorder::click(MouseButton button, Vec2 point, Nanoseconds t, Nanoseconds frame) {
    replay_->steps.push_back({.kind = ReplayStepKind::Click,
                              .at = offset(frame),
                              .time = offset(t),
                              .point = point,
                              .button = button});
}

void ReplayRecorder::update(Nanoseconds now, Vec2 cursor, std::uint8_t walk) {
    replay_->steps.push_back({.kind = ReplayStepKind::Update,
                              .at = offset(now),
                              .time = offset(now),
                              .point = cursor,
                              .walk = walk});
}

void ReplayRecorder::shown(Nanoseconds frame_time, Nanoseconds presented_at) {
    replay_->steps.push_back({.kind = ReplayStepKind::Shown,
                              .at = offset(frame_time),
                              .time = offset(presented_at),
                              .point = {}});
}

void ReplayRecorder::displayed(Nanoseconds frame_time, const FrameDisplay& display) {
    replay_->steps.push_back({.kind = ReplayStepKind::Displayed,
                              .at = offset(frame_time),
                              .time = offset(display.presented_at),
                              .point = {}});
    replay_->displays.push_back({.presented = offset(display.presented_at),
                                 .out = offset(display.out_at),
                                 .vblank = offset(display.scan.vblank),
                                 .period = static_cast<std::int64_t>(display.scan.period),
                                 .total_rows = display.scan.total_rows,
                                 .active_rows = display.scan.active_rows,
                                 .row_offset = display.row_offset,
                                 .row_scale = display.row_scale});
}

void ReplayRecorder::tone(Nanoseconds frame_time, Nanoseconds put_at) {
    replay_->steps.push_back({.kind = ReplayStepKind::Tone,
                              .at = offset(frame_time),
                              .time = offset(put_at),
                              .point = {}});
}

void ReplayRecorder::tone_output(Nanoseconds frame_time, Nanoseconds put_at, Nanoseconds out_at) {
    replay_->steps.push_back({.kind = ReplayStepKind::ToneOut,
                              .at = offset(frame_time),
                              .time = offset(put_at),
                              .point = {},
                              .until = offset(out_at)});
}

void ReplayRecorder::finish(EndReason why, Nanoseconds t, Nanoseconds frame) {
    replay_->steps.push_back({.kind = ReplayStepKind::Finish,
                              .at = offset(frame),
                              .time = offset(t),
                              .point = {},
                              .button = MouseButton::Left,
                              .reason = why});
}

std::shared_ptr<const Replay> ReplayRecorder::take(const RunRecord& run) {
    replay_->run = run;
    return std::exchange(replay_, std::make_shared<Replay>());
}

ReplayPlayer::ReplayPlayer(std::shared_ptr<const Replay> replay, const RandomFactory& make_random,
                           Nanoseconds start)
    : replay_(std::move(replay)),
      random_(make_random(replay_->run.summary.seed)),
      start_(start),
      game_(replay_->run.summary.options, *random_, start, replay_->run.summary.field),
      frame_time_(start) {
    // Вычет опроса — как у записи: стандартный полупериод в мс точен в
    // четырёх знаках строки замера (D-75).
    game_.set_input_delay(
        static_cast<Nanoseconds>(std::llround(replay_->run.summary.input_ms * 1e6)));
    // Поправка набора оборудования — как у записи (D-89).
    game_.set_correction(
        replay_->run.summary.hardware,
        static_cast<Nanoseconds>(std::llround(replay_->run.summary.correction_ms * 1e6)));
}

Nanoseconds ReplayPlayer::clock(std::int64_t offset) const {
    // Сдвиг по модулю 2^64: отрицательный — раньше начала.
    return start_ + static_cast<Nanoseconds>(offset);
}

void ReplayPlayer::advance(Nanoseconds now) {
    const std::vector<ReplayStep>& steps = replay_->steps;
    // Кадр шага — не раньше начала: запись так не делает, а испорченный файл
    // с отрицательным кадром иначе остановил бы проигрывание.
    while (next_ < steps.size() && clock(std::max<std::int64_t>(steps[next_].at, 0)) <= now) {
        const ReplayStep& s = steps[next_++];
        switch (s.kind) {
            case ReplayStepKind::Click: game_.click(s.button, s.point, clock(s.time)); break;
            case ReplayStepKind::Update:
                game_.update(clock(s.at), s.point, s.walk);
                cursor_ = s.point;
                frame_time_ = clock(s.at);
                break;
            case ReplayStepKind::Shown: game_.frame_presented(clock(s.at), clock(s.time)); break;
            case ReplayStepKind::Tone: game_.tone_played(clock(s.time)); break;
            case ReplayStepKind::ToneOut:
                (void)game_.tone_output(clock(s.time), clock(s.until));
                break;
            case ReplayStepKind::Finish: game_.finish(s.reason, clock(s.time)); break;
            case ReplayStepKind::Displayed: {
                if (next_display_ >= replay_->displays.size()) break;
                const ReplayDisplay& d = replay_->displays[next_display_++];
                game_.frame_displayed({.presented_at = clock(d.presented),
                                       .out_at = clock(d.out),
                                       .scan = {.vblank = clock(d.vblank),
                                                .period = static_cast<Nanoseconds>(d.period),
                                                .total_rows = d.total_rows,
                                                .active_rows = d.active_rows},
                                       .row_offset = d.row_offset,
                                       .row_scale = d.row_scale});
                break;
            }
        }
    }
}

}  // namespace aim::core
