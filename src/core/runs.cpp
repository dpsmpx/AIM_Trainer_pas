#include "core/runs.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <system_error>

#include "core/hardware.h"
#include "core/latency.h"
#include "core/text.h"

namespace aim::core {

namespace {

// Полей в строке.
constexpr std::size_t kRunFields = 56;
// Угол наводки префайра (D-67) — не больше полуоборота.
constexpr double kMaxAimAngle = 180.0;
// Возврат после разворота стрейфа (D-103) — не дольше захода.
constexpr double kMaxReturnMs = kMaxLifetimeMs;
// Вычет вывода кадра у реакции — не больше этого: дольше — испорченная
// строка (D-75; вывод — несколько обновлений монитора).
constexpr double kMaxDeductionMs = 1000.0;

std::optional<bool> parse_flag(std::string_view word, std::string_view yes, std::string_view no) {
    if (word == yes) return true;
    if (word == no) return false;
    return std::nullopt;
}

std::optional<std::uint64_t> parse_u64(std::string_view text) {
    std::uint64_t value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
    return value;
}

}  // namespace

std::optional<LocalTime> parse_when(std::string_view date, std::string_view time) {
    const std::vector<std::string_view> d = split(date, '-');
    const std::vector<std::string_view> t = split(time, ':');
    if (d.size() != 3 || t.size() != 3) return std::nullopt;
    const auto year = parse_int(d[0]);
    const auto month = parse_int(d[1]);
    const auto day = parse_int(d[2]);
    const auto hour = parse_int(t[0]);
    const auto minute = parse_int(t[1]);
    const auto second = parse_int(t[2]);
    if (!year || !month || !day || !hour || !minute || !second) return std::nullopt;
    if (*month < 1 || *month > 12 || *day < 1 || *day > 31 || *hour < 0 || *hour > 23 ||
        *minute < 0 || *minute > 59 || *second < 0 || *second > 60)
        return std::nullopt;
    return LocalTime{.year = *year,
                     .month = *month,
                     .day = *day,
                     .hour = *hour,
                     .minute = *minute,
                     .second = *second};
}

std::string_view end_word(EndReason end) {
    switch (end) {
        case EndReason::None: return "none";
        case EndReason::Lives: return "lives";
        case EndReason::Time: return "time";
        case EndReason::Bomb: return "bomb";
        case EndReason::GaveUp: return "esc";
        case EndReason::ToMenu: return "menu";
    }
    return "none";
}

std::optional<EndReason> parse_end(std::string_view word) {
    for (const EndReason e : {EndReason::None, EndReason::Lives, EndReason::Time, EndReason::Bomb,
                              EndReason::GaveUp, EndReason::ToMenu})
        if (end_word(e) == word) return e;
    return std::nullopt;
}

std::string run_line(const RunRecord& run) {
    const GameSummary& s = run.summary;
    const MeasureOptions o = normalized(s.options);
    const LocalTime& w = run.when;
    return std::format(
        "{:04}-{:02}-{:02},{:02}:{:02}:{:02},{},{},{},{},{},{},{},{},{},{},{},{},"
        "{},{},{},{},{},{},{},{:.2f},{:.2f},{:.2f},{:.2f},{},{},{},{},{},{},{},{},{},"
        "{:.2f},{:.2f},{},{:.2f},{:.4f},{},{},{},{},{},{},{},{},{},{:.4f},{},{:.2f},{},{},{},"
        "{:.2f},{:.2f}",
        w.year, w.month, w.day, w.hour, w.minute, w.second, s.seed, stimulus_word(o.stimulus),
        action_word(o.action), buttons_word(o.buttons), o.moving ? 1 : 0, o.grows ? "grow" : "full",
        o.bombs ? 1 : 0, o.target_size, o.lifetime_ms, ending_word(o.ending), o.lives, o.duration_s,
        s.score, s.hits, s.shots, s.misses, s.expired, s.tracked, s.max_combo, s.accuracy,
        s.precision, s.avg_reaction_ms, s.median_reaction_ms, s.duration_ms, end_word(s.end),
        s.field.w, s.field.h, o.targets, o.speedup ? 1 : 0, arena_word(o.arena),
        range_word(o.range), o.walking ? 1 : 0, s.avg_net_ms, s.median_net_ms, s.display_hits,
        s.display_ms, s.input_ms, o.catch_trials ? 1 : 0, s.catch_trials, s.catch_clicks,
        o.cue ? 1 : 0, s.cue_false, s.cue_false_clicks, buttons_word(o.choice), s.choice_errors,
        s.hardware, s.correction_ms, o.prefire ? 1 : 0, s.aim_angle_deg, dash_word(o.dash),
        o.wave ? 1 : 0, strafe_word(o.strafe), s.hold_pct, s.return_ms);
}

std::optional<RunRecord> parse_run_line(std::string_view line) {
    const std::vector<std::string_view> f = split(line, ',');
    if (f.size() != kRunFields) return std::nullopt;
    // Поле не меньше 800×600 (D-52): иное — испорченная строка.
    const auto field_w = parse_int(f[27]);
    const auto field_h = parse_int(f[28]);
    if (!field_w || !field_h || *field_w < kWindowWidth || *field_h < kWindowHeight ||
        *field_w > kMaxFieldSide || *field_h > kMaxFieldSide)
        return std::nullopt;
    const Field field{*field_w, *field_h};
    const auto n = parse_int(f[29]);
    const auto fast = parse_flag(f[30], "1", "0");
    const auto a = parse_arena(f[31]);
    const auto r = parse_range(f[32]);
    const auto walk = parse_flag(f[33], "1", "0");
    if (!n || !fast || !a || !r || !walk) return std::nullopt;
    const int targets = *n;
    const bool speedup = *fast;
    const Arena arena = *a;
    const Range range = *r;
    const bool walking = *walk;
    // Префайр (D-67), перебежка (D-66); волна и стрейф (D-103): опции, доля
    // удержания, %, и возврат после разворота, мс.
    const auto prefire_flag = parse_flag(f[49], "1", "0");
    const auto angle = parse_real(f[50]);
    const auto dash_value = parse_dash(f[51]);
    const auto wave_flag = parse_flag(f[52], "1", "0");
    const auto strafe_value = parse_strafe(f[53]);
    const auto hold = parse_real(f[54]);
    const auto back = parse_real(f[55]);
    if (!prefire_flag || !angle || !dash_value || *angle < 0.0 || *angle > kMaxAimAngle ||
        !wave_flag || !strafe_value || !hold || !back || *hold < 0.0 || *hold > 100.0 ||
        *back < 0.0 || *back > kMaxReturnMs)
        return std::nullopt;
    const bool prefire = *prefire_flag;
    const double aim_angle = *angle;
    const Dash dash = *dash_value;
    const bool wave = *wave_flag;
    const Strafe strafe = *strafe_value;
    const double hold_pct = *hold;
    const double return_ms = *back;
    // Пустые пробы (D-83), подсказка (D-86), выбор кнопки (D-84) и набор
    // оборудования (D-89).
    const auto catch_flag = parse_flag(f[39], "1", "0");
    const auto count = parse_int(f[40]);
    const auto clicks = parse_int(f[41]);
    const auto cue_flag = parse_flag(f[42], "1", "0");
    const auto cue_count = parse_int(f[43]);
    const auto cue_after = parse_int(f[44]);
    const auto choice_word = parse_buttons(f[45]);
    const auto errors = parse_int(f[46]);
    const auto corr = parse_real(f[48]);
    if (!catch_flag || !count || !clicks || !cue_flag || !cue_count || !cue_after || !choice_word ||
        !errors || !corr)
        return std::nullopt;
    // Набор: имя — как пишет программа; поправка — в границах, без набора —
    // 0.
    const std::string hardware(f[47]);
    const double correction_ms = *corr;
    if (clean_hardware_name(hardware) != hardware || correction_ms < 0.0 ||
        correction_ms > kMaxMonitorMs + kMaxMouseMs || (hardware.empty() && correction_ms > 0.0))
        return std::nullopt;
    const bool catch_trials = *catch_flag;
    const int catch_count = *count;
    const int catch_clicks = *clicks;
    const bool cue = *cue_flag;
    const int cue_false = *cue_count;
    const int cue_clicks = *cue_after;
    const Buttons choice = *choice_word;
    const int choice_errors = *errors;
    RunRecord run;
    const auto when = parse_when(f[0], f[1]);
    const auto seed = parse_u64(f[2]);
    const auto stimulus = parse_stimulus(f[3]);
    const auto action = parse_action(f[4]);
    const auto buttons = parse_buttons(f[5]);
    const auto moving = parse_flag(f[6], "1", "0");
    const auto grows = parse_flag(f[7], "grow", "full");
    const auto bombs = parse_flag(f[8], "1", "0");
    const auto size = parse_int(f[9]);
    const auto lifetime = parse_int(f[10]);
    const auto ending = parse_ending(f[11]);
    const auto lives = parse_int(f[12]);
    const auto duration = parse_int(f[13]);
    if (!when || !seed || !stimulus || !action || !buttons || !moving || !grows || !bombs ||
        !size || !lifetime || !ending || !lives || !duration)
        return std::nullopt;
    const auto score = parse_int(f[14]);
    const auto hits = parse_int(f[15]);
    const auto shots = parse_int(f[16]);
    const auto misses = parse_int(f[17]);
    const auto expired = parse_int(f[18]);
    const auto tracked = parse_int(f[19]);
    const auto max_combo = parse_int(f[20]);
    const auto accuracy = parse_real(f[21]);
    const auto precision = parse_real(f[22]);
    const auto avg = parse_real(f[23]);
    const auto med = parse_real(f[24]);
    const auto run_ms = parse_int(f[25]);
    const auto end = parse_end(f[26]);
    if (!score || !hits || !shots || !misses || !expired || !tracked || !max_combo || !accuracy ||
        !precision || !avg || !med || !run_ms || !end)
        return std::nullopt;
    // Меры вне смысла — испорченная строка, а не замер (AUD-50). Реакция —
    // в пределах замера: ожидание сигнала по жизням не ограничено.
    const double max_reaction = std::max(1e6, static_cast<double>(*run_ms) + 1.0);
    if (*score < 0 || *hits < 0 || *shots < 0 || *misses < 0 || *expired < 0 || *tracked < 0 ||
        *max_combo < 0 || *run_ms < 0 || *accuracy < 0 || *accuracy > 100 || *precision < 0 ||
        *precision > 100 || *avg < 0 || *avg > max_reaction || *med < 0 || *med > max_reaction)
        return std::nullopt;
    run.when = *when;
    GameSummary& s = run.summary;
    s.seed = *seed;
    const MeasureOptions written{.stimulus = *stimulus,
                                 .action = *action,
                                 .buttons = *buttons,
                                 .moving = *moving,
                                 .grows = *grows,
                                 .bombs = *bombs,
                                 .target_size = *size,
                                 .lifetime_ms = *lifetime,
                                 .ending = *ending,
                                 .lives = *lives,
                                 .duration_s = *duration,
                                 .targets = targets,
                                 .speedup = speedup,
                                 .arena = arena,
                                 .range = range,
                                 .dash = dash,
                                 .walking = walking,
                                 .prefire = prefire,
                                 .catch_trials = catch_trials,
                                 .cue = cue,
                                 .choice = choice,
                                 .wave = wave,
                                 .strafe = strafe};
    // Опции вне границ конструктора — испорченная строка: зажатые в
    // границы, они попали бы в рекорды чужого набора (AUD-50); у 3D
    // противников — не больше kMaxEnemies (D-61).
    if (MeasureOptions bounds = written; reset_out_of_range(bounds) > 0) return std::nullopt;
    if (written.stimulus == Stimulus::Peek && written.targets > kMaxEnemies) return std::nullopt;
    // Пустые пробы и выбор кнопки — только у смены цвета, подсказка — у неё
    // и у 3D (признаки), и с опцией; щелчки в пустых пробах и
    // после ложных подсказок — фальстарты, ошибки выбора — промахи (D-83,
    // D-86, D-84).
    const bool peek = written.stimulus == Stimulus::Peek;
    if ((catch_trials || choice != Buttons::Left) && written.stimulus != Stimulus::Screen)
        return std::nullopt;
    if (cue && written.stimulus != Stimulus::Screen && !peek) return std::nullopt;
    // Префайр — только у 3D (D-67), угол наводки — у префайра и признаков
    // 3D (D-86); перебежка — только на площадке (D-66).
    if (prefire && !peek) return std::nullopt;
    if (aim_angle > 0.0 && !prefire && !(cue && peek)) return std::nullopt;
    if (dash != Dash::None && (written.stimulus != Stimulus::Peek || written.arena != Arena::Yard))
        return std::nullopt;
    // Волна — на площадке без перебежки, префайра и признаков; у круга нет
    // префайра и признаков (D-103).
    if (wave && (!peek || written.arena != Arena::Yard || dash != Dash::None || prefire || cue))
        return std::nullopt;
    if (peek && written.arena == Arena::Ring && (prefire || cue)) return std::nullopt;
    // Стрейф — на площадке без перебежки, волны, префайра и признаков, один
    // противник; удержание и возврат — только у него (D-103).
    if (strafe != Strafe::None && (!peek || written.arena != Arena::Yard || dash != Dash::None ||
                                   wave || prefire || cue || written.targets != 1))
        return std::nullopt;
    if (strafe == Strafe::None && (hold_pct > 0.0 || return_ms > 0.0)) return std::nullopt;
    if (catch_count < 0 || catch_clicks < 0 || cue_false < 0 || cue_clicks < 0 ||
        choice_errors < 0 || catch_clicks + cue_clicks + choice_errors > *misses ||
        (!catch_trials && (catch_count > 0 || catch_clicks > 0)) ||
        (!cue && (cue_false > 0 || cue_clicks > 0)) ||
        (choice == Buttons::Left && choice_errors > 0))
        return std::nullopt;
    s.options = normalized(written);
    s.score = *score;
    s.hits = *hits;
    s.shots = *shots;
    s.misses = *misses;
    s.expired = *expired;
    s.tracked = *tracked;
    s.max_combo = *max_combo;
    s.accuracy = *accuracy;
    s.precision = *precision;
    s.avg_reaction_ms = *avg;
    s.median_reaction_ms = *med;
    s.duration_ms = *run_ms;
    s.end = *end;
    s.field = field;
    s.catch_trials = catch_count;
    s.catch_clicks = catch_clicks;
    s.cue_false = cue_false;
    s.cue_false_clicks = cue_clicks;
    s.choice_errors = choice_errors;
    s.hardware = hardware;
    s.correction_ms = correction_ms;
    s.aim_angle_deg = aim_angle;
    s.hold_pct = hold_pct;
    s.return_ms = return_ms;
    // Чистая реакция и вычет (D-75): чистая — не больше измеренной, вычеты —
    // в своих пределах.
    const auto net_avg = parse_real(f[34]);
    const auto net_med = parse_real(f[35]);
    const auto display_hits = parse_int(f[36]);
    const auto display = parse_real(f[37]);
    const auto input = parse_real(f[38]);
    if (!net_avg || !net_med || !display_hits || !display || !input) return std::nullopt;
    if (*net_avg < 0 || *net_avg > *avg + 0.01 || *net_med < 0 || *net_med > *med + 0.01 ||
        *display_hits < 0 || *display_hits > *hits || *display < 0 || *display > kMaxDeductionMs ||
        *input < 0 || *input > to_ms(kMaxPollingPeriod))
        return std::nullopt;
    s.avg_net_ms = *net_avg;
    s.median_net_ms = *net_med;
    s.display_hits = *display_hits;
    s.display_ms = *display;
    s.input_ms = *input;
    return run;
}

std::vector<RunRecord> read_runs(std::string_view csv, std::size_t* skipped) {
    std::vector<RunRecord> runs;
    std::size_t bad = 0;
    for (const std::string_view line : split_lines(csv)) {
        if (line.empty() || line.starts_with('#') || line == kRunsHeader) continue;
        if (auto run = parse_run_line(line)) {
            runs.push_back(std::move(*run));
        } else {
            ++bad;
        }
    }
    if (skipped != nullptr) *skipped = bad;
    return runs;
}

std::string export_file_name(int profile, const LocalTime& when) {
    return std::format("export_profile{}_{}{:02}{:02}.csv", profile, when.year, when.month,
                       when.day);
}

}  // namespace aim::core
