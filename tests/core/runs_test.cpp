// История замеров profileN_runs.csv (D-38): все параметры и меры замера, в
// строке и обратно без потерь.

#include "core/runs.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/profile_file.h"

namespace aim::core {
namespace {

// Группы столбцов в конце строки sample(): волна и стрейф (D-103),
// префайр и перебежка (D-67, D-66), пустые пробы, подсказка, выбор кнопки
// и набор оборудования (D-83, D-86, D-84, D-89), чистая реакция и вычет
// (D-75). Длина групп у строк тестов та же.
constexpr std::string_view kWaveTail = ",0,none,0.00,0.00";
constexpr std::string_view kPrefireTail = ",0,0.00,none";
constexpr std::string_view kCatchTail = ",0,0,0,0,0,0,left,0,,0.0000";
constexpr std::string_view kNetTail = ",400.25,386.50,28,9.75,0.5000";

// Где в строке начинается группа: волны, префайра, пустых проб, чистой
// реакции.
std::size_t wave_at(const std::string& line) {
    return line.size() - kWaveTail.size();
}
std::size_t prefire_at(const std::string& line) {
    return wave_at(line) - kPrefireTail.size();
}
std::size_t catch_at(const std::string& line) {
    return prefire_at(line) - kCatchTail.size();
}
std::size_t net_at(const std::string& line) {
    return catch_at(line) - kNetTail.size();
}

// Строка line, где столбцы from…to заменены на part.
std::string spliced(const std::string& line, std::size_t from, std::size_t to,
                    std::string_view part) {
    return line.substr(0, from) + std::string(part) + line.substr(to);
}

// Строка line, где кусок was (один раз в строке) заменён на part.
std::string replaced(std::string line, std::string_view was, std::string_view part) {
    const std::size_t at = line.find(was);
    if (at != std::string::npos) line.replace(at, was.size(), part);
    return line;
}

RunRecord sample() {
    RunRecord r;
    r.when = {.year = 2026, .month = 10, .day = 16, .hour = 9, .minute = 5, .second = 7};
    GameSummary& s = r.summary;
    s.options = preset_options(
        2, {.target_size = 36, .lifetime_ms = 1200, .lives = 9, .ending = Ending::Lives});
    s.seed = 1234567890123ULL;
    s.score = 345;
    s.hits = 30;
    s.shots = 33;
    s.misses = 3;
    s.expired = 4;
    s.tracked = 0;
    s.max_combo = 12;
    s.accuracy = 90.91;
    s.precision = 71.25;
    s.avg_reaction_ms = 412.5;
    s.median_reaction_ms = 398.75;
    s.avg_net_ms = 400.25;
    s.median_net_ms = 386.5;
    s.display_hits = 28;
    s.display_ms = 9.75;
    s.input_ms = 0.5;
    s.duration_ms = 54321;
    s.end = EndReason::Lives;
    return r;
}

TEST(Runs, LineRoundTrip) {
    const RunRecord r = sample();
    const std::string line = run_line(r);
    EXPECT_EQ(line,
              "2026-10-16,09:05:07,1234567890123,target,click,color,0,grow,1,36,1200,lives,9,60,"
              "345,30,33,3,4,0,12,90.91,71.25,412.50,398.75,54321,lives,800,600,1,0,doorway,any,1,"
              "400.25,386.50,28,9.75,0.5000,0,0,0,0,0,0,left,0,,0.0000,0,0.00,none,0,none,0.00,"
              "0.00");
    const auto parsed = parse_run_line(line);
    ASSERT_TRUE(parsed.has_value());
    const RunRecord back = parsed.value_or(RunRecord{});
    EXPECT_EQ(back.when, r.when);
    EXPECT_EQ(back.summary.options, r.summary.options);
    EXPECT_EQ(run_line(back), line);
}

TEST(Runs, OnlyLinesOfTheCurrentLengthAreRuns) {
    // До выпуска формат один (D-108): короче или длиннее — не замер.
    const std::string line = run_line(sample());
    EXPECT_FALSE(parse_run_line(line.substr(0, wave_at(line))));
    EXPECT_FALSE(parse_run_line(line.substr(0, net_at(line))));
    EXPECT_FALSE(parse_run_line(line + ",0"));
}

TEST(Runs, NetReactionRoundTrip) {
    // Чистая реакция и вычет (D-75).
    const std::string line = run_line(sample());
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_DOUBLE_EQ(back.avg_net_ms, 400.25);
    EXPECT_DOUBLE_EQ(back.median_net_ms, 386.5);
    EXPECT_EQ(back.display_hits, 28);
    EXPECT_DOUBLE_EQ(back.display_ms, 9.75);
    EXPECT_DOUBLE_EQ(back.input_ms, 0.5);
    EXPECT_TRUE(deducted(back));
    // Чистая больше измеренной, реакций с вычетом больше попаданий, вычет
    // вне пределов, не число — испорченная строка.
    for (const std::string_view bad :
         {",420.00,386.50,28,9.75,0.5000", ",400.25,399.00,28,9.75,0.5000",
          ",400.25,386.50,31,9.75,0.5000", ",400.25,386.50,28,-1.00,0.5000",
          ",400.25,386.50,28,1500.00,0.5000", ",400.25,386.50,28,9.75,9.0000",
          ",400.25,386.50,x,9.75,0.5000", ",400.25,386.50,28,9.75,"})
        EXPECT_FALSE(parse_run_line(spliced(line, net_at(line), catch_at(line), bad))) << bad;
}

TEST(Runs, CatchTrialsRoundTrip) {
    // Пустые пробы (D-83): опция, их число и щелчки в них.
    RunRecord r = sample();
    r.summary.options = preset_options(0, {});
    r.summary.options.catch_trials = true;
    r.summary.catch_trials = 4;
    r.summary.catch_clicks = 1;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, prefire_at(line)).ends_with(",1,4,1,0,0,0,left,0,,0.0000")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.catch_trials);
    EXPECT_EQ(back.catch_trials, 4);
    EXPECT_EQ(back.catch_clicks, 1);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    // Флаг не 0/1, не число, щелчков больше фальстартов (3), пустые пробы без
    // опции — испорченная строка.
    for (const std::string_view bad : {",2,4,1", ",1,x,1", ",1,4,", ",1,4,9", ",0,4,0", ",0,0,1"})
        EXPECT_FALSE(parse_run_line(spliced(line, catch_at(line), prefire_at(line),
                                            std::string(bad) + ",0,0,0,left,0,,0.0000")))
            << bad;
    // Пустые пробы — только у смены цвета.
    const std::string target = run_line(sample());
    EXPECT_FALSE(parse_run_line(
        spliced(target, catch_at(target), prefire_at(target), ",1,0,0,0,0,0,left,0,,0.0000")));
}

TEST(Runs, CueRoundTrip) {
    // Подсказка (D-86): опция, ложных подсказок и щелчков после них — после
    // пустых проб.
    RunRecord r = sample();
    r.summary.options = preset_options(0, {});
    r.summary.options.cue = true;
    r.summary.cue_false = 5;
    r.summary.cue_false_clicks = 2;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, prefire_at(line)).ends_with(",0,0,0,1,5,2,left,0,,0.0000")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.cue);
    EXPECT_EQ(back.cue_false, 5);
    EXPECT_EQ(back.cue_false_clicks, 2);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    // Флаг не 0/1, не число, щелчков с пустыми пробами больше фальстартов
    // (3), ложные подсказки без опции — испорченная строка.
    for (const std::string_view bad : {",0,0,0,2,5,2", ",0,0,0,1,x,2", ",0,0,0,1,5,",
                                       ",1,0,2,1,5,2", ",0,0,0,0,5,0", ",0,0,0,0,0,1"})
        EXPECT_FALSE(parse_run_line(
            spliced(line, catch_at(line), prefire_at(line), std::string(bad) + ",left,0,,0.0000")))
            << bad;
    // Подсказка — только у смены цвета и у 3D (признаки).
    const std::string target = run_line(sample());
    EXPECT_FALSE(parse_run_line(
        spliced(target, catch_at(target), prefire_at(target), ",0,0,0,1,0,0,left,0,,0.0000")));
}

TEST(Runs, PeekCueRoundTripWithAimAngle) {
    // Признаки у 3D (D-86) — та же опция cue, ложных и выстрелов после них —
    // в тех же столбцах; угол наводки — и без префайра.
    RunRecord r = sample();
    r.summary.options = preset_options(5, {});
    r.summary.options.cue = true;
    r.summary.cue_false = 2;
    r.summary.cue_false_clicks = 1;
    r.summary.aim_angle_deg = 4.5;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, wave_at(line)).ends_with(",0,0,0,1,2,1,left,0,,0.0000,0,4.50,none"))
        << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.cue);
    EXPECT_FALSE(back.options.prefire);
    EXPECT_EQ(back.cue_false, 2);
    EXPECT_EQ(back.cue_false_clicks, 1);
    EXPECT_DOUBLE_EQ(back.aim_angle_deg, 4.5);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    // Без признаков угол у 3D — только с префайром.
    const std::string plain = replaced(line, ",0,0,0,1,2,1,", ",0,0,0,0,0,0,");
    EXPECT_FALSE(parse_run_line(plain)) << plain;
}

TEST(Runs, ChoiceRoundTrip) {
    // Выбор кнопки (D-84): кнопки у смены цвета и ошибок выбора.
    RunRecord r = sample();
    r.summary.options = preset_options(0, {});
    r.summary.options.choice = Buttons::Four;
    r.summary.choice_errors = 2;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, prefire_at(line)).ends_with(",0,0,0,0,0,0,color4,2,,0.0000"))
        << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_EQ(back.options.choice, Buttons::Four);
    EXPECT_EQ(back.choice_errors, 2);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    // Не слово кнопок, не число, ошибок больше промахов (3) вместе со
    // щелчками в пустых пробах, ошибки без выбора — испорченная строка.
    for (const std::string_view bad : {",0,0,0,0,0,0,blue,2", ",0,0,0,0,0,0,color4,x",
                                       ",0,0,0,0,0,0,color4,4", ",0,0,0,0,0,0,left,1"})
        EXPECT_FALSE(parse_run_line(
            spliced(line, catch_at(line), prefire_at(line), std::string(bad) + ",,0.0000")))
            << bad;
    // Выбор — только у смены цвета.
    const std::string target = run_line(sample());
    EXPECT_FALSE(parse_run_line(
        spliced(target, catch_at(target), prefire_at(target), ",0,0,0,0,0,0,color,0,,0.0000")));
}

TEST(Runs, HardwareRoundTrip) {
    // Набор оборудования и вычтенная поправка (D-89) — в конце группы.
    RunRecord r = sample();
    r.summary.hardware = "LG + G Pro";
    r.summary.correction_ms = 7.5;
    const std::string line = run_line(r);
    constexpr std::string_view kSet = ",LG + G Pro,7.5000";
    EXPECT_TRUE(line.substr(0, prefire_at(line)).ends_with(kSet)) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_EQ(back.hardware, "LG + G Pro");
    EXPECT_DOUBLE_EQ(back.correction_ms, 7.5);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    // Не число, вне границ, имя не как пишет программа, поправка без набора.
    const std::size_t set_at = prefire_at(line) - kSet.size();
    for (const std::string_view bad :
         {",LG,x", ",LG,-1.0000", ",LG,999.0000", ", LG,1.0000", ",,2.0000"})
        EXPECT_FALSE(parse_run_line(spliced(line, set_at, prefire_at(line), bad))) << bad;
    EXPECT_TRUE(parse_run_line(spliced(line, set_at, prefire_at(line), ",LG,0.0000")))
        << "набор с нулевой поправкой";
}

TEST(Runs, PrefireRoundTrip) {
    // Префайр (D-67): опция и средний угол наводки.
    RunRecord r = sample();
    r.summary.options = preset_options(9, {});
    r.summary.aim_angle_deg = 3.25;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, wave_at(line)).ends_with(",1,3.25,none")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.prefire);
    EXPECT_DOUBLE_EQ(back.aim_angle_deg, 3.25);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    // Флаг не 0/1, угол не число или вне 0…180, угол без опции, префайр не у
    // 3D.
    for (const std::string_view bad :
         {",2,1.00,none", ",1,x,none", ",1,-1.00,none", ",1,181.00,none", ",0,1.00,none"})
        EXPECT_FALSE(parse_run_line(spliced(line, prefire_at(line), wave_at(line), bad))) << bad;
    const std::string target = run_line(sample());
    EXPECT_FALSE(
        parse_run_line(spliced(target, prefire_at(target), wave_at(target), ",1,0.00,none")))
        << "у цели префайра нет";
}

TEST(Runs, DashRoundTripOnlyInTheYard) {
    // Перебежка (D-66) — слово в группе префайра; только на площадке.
    RunRecord r = sample();
    r.summary.options = preset_options(10, {});
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, wave_at(line)).ends_with(",0,0.00,run")) << line;
    EXPECT_NE(line.find(",yard,any,1,"), std::string::npos) << line;
    EXPECT_EQ(parse_run_line(line).value_or(RunRecord{}).summary.options.dash, Dash::Run);
    for (const std::string_view bad : {",0,0.00,sprint", ",0,0.00,"})
        EXPECT_FALSE(parse_run_line(spliced(line, prefire_at(line), wave_at(line), bad))) << bad;
    EXPECT_FALSE(parse_run_line(replaced(line, ",yard,", ",doorway,")))
        << "у прохода перебежки нет";
}

TEST(Runs, WaveRoundTripOnlyInTheYardWithoutDash) {
    // Волна (D-103) — флаг в конце строки; только на площадке без
    // перебежки, префайра и признаков.
    RunRecord r = sample();
    r.summary.options = preset_options(11, {});
    const std::string line = run_line(r);
    EXPECT_TRUE(line.ends_with(",0,0.00,none,1,none,0.00,0.00")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.wave);
    EXPECT_EQ(back.options.targets, 3);
    EXPECT_FALSE(parse_run_line(spliced(line, wave_at(line), line.size(), ",2,none,0.00,0.00")))
        << "флаг — 0 или 1";
    EXPECT_FALSE(parse_run_line(replaced(line, ",none,1", ",run,1"))) << "у перебежки волны нет";
    EXPECT_FALSE(parse_run_line(replaced(line, ",yard,", ",doorway,"))) << "у прохода волны нет";
    EXPECT_FALSE(parse_run_line(replaced(line, ",0,0.00,none,1", ",1,0.00,none,1")))
        << "у волны префайра нет";
}

TEST(Runs, StrafeRoundTripWithHoldAndReturn) {
    // Стрейф (D-103) — опция, доля удержания и возврат в конце строки;
    // только на площадке без перебежки и волны, один противник;
    // удержание и возврат без стрейфа и вне границ — испорченная строка.
    RunRecord r = sample();
    r.summary.options = preset_options(13, {});
    r.summary.hold_pct = 72.5;
    r.summary.return_ms = 183.25;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.ends_with(",0,run,72.50,183.25")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_EQ(back.options.strafe, Strafe::Run);
    EXPECT_DOUBLE_EQ(back.hold_pct, 72.5);
    EXPECT_DOUBLE_EQ(back.return_ms, 183.25);
    const auto with_tail = [&](std::string_view tail) {
        return line.substr(0, line.size() - std::string_view(",run,72.50,183.25").size()) +
               std::string(tail);
    };
    EXPECT_FALSE(parse_run_line(with_tail(",run,100.50,183.25"))) << "доля — до 100 %";
    EXPECT_FALSE(parse_run_line(with_tail(",run,72.50,-1.00")));
    EXPECT_FALSE(parse_run_line(with_tail(",jog,72.50,183.25"))) << "слово — none, walk, run";
    EXPECT_FALSE(parse_run_line(with_tail(",none,72.50,183.25"))) << "удержание — только у стрейфа";
    std::string doorway = line;
    doorway.replace(doorway.find(",yard,"), 6, ",doorway,");
    EXPECT_FALSE(parse_run_line(doorway)) << "у прохода стрейфа нет";
    std::string wave = line;
    wave.replace(wave.find(",none,0,run,"), 12, ",none,1,run,");
    EXPECT_FALSE(parse_run_line(wave)) << "у волны стрейфа нет";
}

TEST(Runs, FourButtonsWordRoundTrip) {
    // Четыре кнопки (D-55) — слово color4 в том же столбце.
    RunRecord r = sample();
    r.summary.options.buttons = Buttons::Four;
    const std::string line = run_line(r);
    EXPECT_NE(line.find(",click,color4,"), std::string::npos) << line;
    const auto parsed = parse_run_line(line);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed.value_or(RunRecord{}).summary.options.buttons, Buttons::Four);
    std::string bad = line;
    bad.replace(bad.find("color4"), 6, "color5");
    EXPECT_FALSE(parse_run_line(bad)) << "слово не то — испорченная строка";
}

TEST(Runs, TargetsAndSpeedupRoundTrip) {
    // Число целей и ускорение (D-56, D-57).
    RunRecord r = sample();
    r.summary.options.targets = 4;
    r.summary.options.speedup = true;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, net_at(line)).ends_with(",800,600,4,1,doorway,any,1")) << line;
    const RunRecord back = parse_run_line(line).value_or(RunRecord{});
    EXPECT_EQ(back.summary.options.targets, 4);
    EXPECT_TRUE(back.summary.options.speedup);
    // Целей вне 1…5, не число, ускорение не 0/1 — испорченная строка.
    for (const std::string_view bad : {",0,1", ",6,1", ",x,1", ",2,2", ",2,"})
        EXPECT_FALSE(parse_run_line(
            replaced(line, ",800,600,4,1,doorway", ",800,600" + std::string(bad) + ",doorway")))
            << bad;
}

TEST(Runs, PeekOptionsRoundTrip) {
    // Сцена, дальность и ходьба 3D (D-60, D-61).
    RunRecord r = sample();
    MeasureOptions& o = r.summary.options;
    o = preset_options(6, {});
    o.range = Range::Mid;
    o.walking = false;
    o.targets = 2;
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, net_at(line)).ends_with(",800,600,2,0,yard,mid,0")) << line;
    EXPECT_EQ(parse_run_line(line).value_or(RunRecord{}).summary.options, o);
    for (const std::string_view bad : {",room,mid,0", ",yard,close,0", ",yard,mid,2", ",yard,mid,"})
        EXPECT_FALSE(parse_run_line(replaced(line, ",yard,mid,0", bad))) << bad;
    // Противников больше четырёх у 3D не бывает (D-103): зажатая строка
    // попала бы в чужой набор (AUD-50).
    const std::string five = replaced(line, ",2,0,yard", ",5,0,yard");
    EXPECT_FALSE(parse_run_line(five)) << five;
    // Два прохода (D-66) — слово doors.
    o = preset_options(8, {});
    const std::string doors = run_line(r);
    EXPECT_NE(doors.find(",doors,any,1,"), std::string::npos) << doors;
    EXPECT_EQ(parse_run_line(doors).value_or(RunRecord{}).summary.options, o);
}

TEST(Runs, FieldIsWritten) {
    // Поле замера (D-52).
    RunRecord r = sample();
    r.summary.field = {.w = 1920, .h = 1017};
    const std::string line = run_line(r);
    EXPECT_TRUE(line.substr(0, net_at(line)).ends_with(",lives,1920,1017,1,0,doorway,any,1"))
        << line;
    EXPECT_EQ(parse_run_line(line).value_or(RunRecord{}).summary.field, (Field{1920, 1017}));
    // Поле меньше 800×600, больше предела или не число — испорченная строка.
    for (const std::string_view bad : {",799,600", ",800,599", ",99999,600", ",800,x", ",,600"})
        EXPECT_FALSE(
            parse_run_line(replaced(line, ",lives,1920,1017,", ",lives" + std::string(bad) + ",")))
            << bad;
}

TEST(Runs, OnlyTheCurrentVersionIsCurrent) {
    // Файл истории другой версии (D-108) — не текущий: его откладывают.
    const std::string csv = runs_file_header("\n") + run_line(sample()) + "\n";
    EXPECT_TRUE(current_version(csv, kRunsVersionLine));
    EXPECT_TRUE(current_version("", kRunsVersionLine)) << "пустой — начать в нём";
    EXPECT_FALSE(current_version("# DP AIM Trainer runs v9\n" + run_line(sample()) + "\n",
                                 kRunsVersionLine));
    EXPECT_FALSE(current_version(run_line(sample()), kRunsVersionLine));
}

TEST(Runs, ScreenRunKeepsOnlyItsOptions) {
    RunRecord r = sample();
    r.summary.options = preset_options(0, {});
    r.summary.end = EndReason::Time;
    const auto parsed = parse_run_line(run_line(r));
    ASSERT_TRUE(parsed.has_value());
    const GameSummary back = parsed.value_or(RunRecord{}).summary;
    EXPECT_EQ(back.options.stimulus, Stimulus::Screen);
    EXPECT_EQ(back.options.ending, Ending::Time);
    EXPECT_EQ(back.end, EndReason::Time);
}

TEST(Runs, FileSkipsHeaderAndBrokenLines) {
    std::string csv = runs_file_header("\r\n");
    EXPECT_TRUE(csv.starts_with(kRunsVersionLine));
    csv += run_line(sample()) + "\r\n";
    csv += "broken,line\r\n";
    csv += run_line(sample()).replace(0, 4, "20x6") + "\r\n";  // не дата
    std::string bad_accuracy = run_line(sample());
    bad_accuracy.replace(bad_accuracy.find("90.91"), 5, "190.0");
    csv += bad_accuracy + "\r\n";
    csv += run_line(sample()) + "\r\n";
    std::size_t skipped = 0;
    const std::vector<RunRecord> runs = read_runs(csv, &skipped);
    EXPECT_EQ(runs.size(), 2U);
    EXPECT_EQ(skipped, 3U);
}

TEST(Runs, OutOfBoundsLineIsBroken) {
    // Отрицательный счёт и опции вне границ конструктора — не замер: зажатые
    // в границы, они попали бы в рекорды чужого набора (AUD-50).
    const auto with_field = [](std::size_t index, std::string_view value) {
        std::vector<std::string> fields;
        const std::string line = run_line(sample());
        std::size_t from = 0;
        for (std::size_t comma = line.find(','); comma != std::string::npos;
             from = comma + 1, comma = line.find(',', from))
            fields.push_back(line.substr(from, comma - from));
        fields.push_back(line.substr(from));
        fields.at(index) = value;
        std::string out;
        for (const std::string& f : fields)
            out += (out.empty() ? "" : ",") + f;
        return out;
    };
    EXPECT_TRUE(parse_run_line(with_field(9, "36")).has_value());
    EXPECT_FALSE(parse_run_line(with_field(9, "500")).has_value()) << "размер цели";
    EXPECT_FALSE(parse_run_line(with_field(12, "0")).has_value()) << "жизни";
    EXPECT_FALSE(parse_run_line(with_field(14, "-5")).has_value()) << "счёт";
}

TEST(Runs, LongWaitForSignalIsKept) {
    // Реакция — в пределах замера: ожидание сигнала по жизням дольше
    // 16 минут — замер, а не порча; реакция дольше замера — порча.
    RunRecord r = sample();
    r.summary.avg_reaction_ms = 1'500'000;
    r.summary.median_reaction_ms = 1'500'000;
    r.summary.duration_ms = 1'600'000;
    EXPECT_TRUE(parse_run_line(run_line(r)).has_value()) << "игрок отошёл на 25 минут";
    r.summary.duration_ms = 1'000;
    EXPECT_FALSE(parse_run_line(run_line(r)).has_value()) << "реакция дольше замера";
}

TEST(Runs, EndWordsAndExportName) {
    for (const EndReason e : {EndReason::None, EndReason::Lives, EndReason::Time, EndReason::Bomb,
                              EndReason::GaveUp, EndReason::ToMenu})
        EXPECT_EQ(parse_end(end_word(e)), e);
    EXPECT_FALSE(parse_end("pause").has_value());
    EXPECT_EQ(export_file_name(2, {.year = 2026, .month = 1, .day = 5}),
              "export_profile2_20260105.csv");
}

}  // namespace
}  // namespace aim::core
