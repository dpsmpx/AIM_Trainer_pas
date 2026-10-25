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

// Конец строки версии 9 у sample(): ни волны, ни стрейфа (D-103).
constexpr std::string_view kWaveTail = ",0,none,0.00,0.00";
// Конец строки версии 7 у sample(): префайра и перебежки нет (D-67, D-66).
constexpr std::string_view kPrefireTail = ",0,0.00,none";
// Конец строки версии 6 у sample(): пустых проб, подсказки, выбора кнопки и
// набора оборудования нет (D-83, D-86, D-84, D-89).
constexpr std::string_view kCatchTail = ",0,0,0,0,0,0,left,0,,0.0000";
// Конец строки версии 5 у sample(): чистая реакция и вычет (D-75).
constexpr std::string_view kNetTail = ",400.25,386.50,28,9.75,0.5000";

// Строка без конца версии 9 — строка версий 7 и 8.
std::string v8_of(const std::string& line) {
    return line.substr(0, line.size() - kWaveTail.size());
}

// Строка без концов версий 9 и 7 — строка версии 6.
std::string v6_of(const std::string& line) {
    const std::string v8 = v8_of(line);
    return v8.substr(0, v8.size() - kPrefireTail.size());
}

// Строка без концов версий 7 и 6 — строка версии 5.
std::string v5_of(const std::string& line) {
    const std::string v6 = v6_of(line);
    return v6.substr(0, v6.size() - kCatchTail.size());
}

// Строка без концов версий 6 и 5 — строка версии 4.
std::string v4_of(const std::string& line) {
    const std::string v5 = v5_of(line);
    return v5.substr(0, v5.size() - kNetTail.size());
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

TEST(Runs, NetReactionRoundTripOldLinesAreWithoutDeduction) {
    // Версия 5 (D-75): чистая реакция и вычет — в конце строки; строка
    // версии 4 — без вычета, чистая — как измеренная.
    const std::string line = run_line(sample());
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_DOUBLE_EQ(back.avg_net_ms, 400.25);
    EXPECT_DOUBLE_EQ(back.median_net_ms, 386.5);
    EXPECT_EQ(back.display_hits, 28);
    EXPECT_DOUBLE_EQ(back.display_ms, 9.75);
    EXPECT_DOUBLE_EQ(back.input_ms, 0.5);
    EXPECT_TRUE(deducted(back));
    const GameSummary old = parse_run_line(v4_of(line)).value_or(RunRecord{}).summary;
    EXPECT_DOUBLE_EQ(old.avg_net_ms, 412.5);
    EXPECT_DOUBLE_EQ(old.median_net_ms, 398.75);
    EXPECT_EQ(old.display_hits, 0);
    EXPECT_FALSE(deducted(old));
    // Чистая больше измеренной, реакций с вычетом больше попаданий, вычет
    // вне пределов, не число — испорченная строка.
    for (const std::string_view bad :
         {",420.00,386.50,28,9.75,0.5000", ",400.25,399.00,28,9.75,0.5000",
          ",400.25,386.50,31,9.75,0.5000", ",400.25,386.50,28,-1.00,0.5000",
          ",400.25,386.50,28,1500.00,0.5000", ",400.25,386.50,28,9.75,9.0000",
          ",400.25,386.50,x,9.75,0.5000", ",400.25,386.50,28,9.75,"})
        EXPECT_FALSE(parse_run_line(v4_of(line) + std::string(bad))) << bad;
}

TEST(Runs, CatchTrialsRoundTripOldLinesAreWithout) {
    // Версия 6 (D-83): опция пустых проб, их число и щелчки в них — в конце
    // строки; строка версии 5 — без пустых проб.
    RunRecord r = sample();
    r.summary.options = preset_options(0, {});
    r.summary.options.catch_trials = true;
    r.summary.catch_trials = 4;
    r.summary.catch_clicks = 1;
    const std::string line = run_line(r);
    EXPECT_TRUE(v6_of(line).ends_with(",1,4,1,0,0,0,left,0,,0.0000")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.catch_trials);
    EXPECT_EQ(back.catch_trials, 4);
    EXPECT_EQ(back.catch_clicks, 1);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    const std::string v5 = v5_of(line);
    const GameSummary old = parse_run_line(v5).value_or(RunRecord{}).summary;
    EXPECT_FALSE(old.options.catch_trials);
    EXPECT_EQ(old.catch_trials, 0);
    // Флаг не 0/1, не число, щелчков больше фальстартов (3), пустые пробы без
    // опции — испорченная строка.
    for (const std::string_view bad : {",2,4,1", ",1,x,1", ",1,4,", ",1,4,9", ",0,4,0", ",0,0,1"})
        EXPECT_FALSE(parse_run_line(v5 + std::string(bad) + ",0,0,0,left,0,,0.0000")) << bad;
    // Пустые пробы — только у смены цвета.
    EXPECT_FALSE(parse_run_line(v5_of(run_line(sample())) + ",1,0,0,0,0,0,left,0,,0.0000"));
}

TEST(Runs, CueRoundTripOldLinesAreWithout) {
    // Версия 6 (D-86): опция подсказки, ложных подсказок и щелчков после
    // них — в конце строки, после пустых проб.
    RunRecord r = sample();
    r.summary.options = preset_options(0, {});
    r.summary.options.cue = true;
    r.summary.cue_false = 5;
    r.summary.cue_false_clicks = 2;
    const std::string line = run_line(r);
    EXPECT_TRUE(v6_of(line).ends_with(",0,0,0,1,5,2,left,0,,0.0000")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.cue);
    EXPECT_EQ(back.cue_false, 5);
    EXPECT_EQ(back.cue_false_clicks, 2);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    EXPECT_FALSE(parse_run_line(v5_of(line)).value_or(RunRecord{}).summary.options.cue)
        << "строка версии 5 — без подсказки";
    // Флаг не 0/1, не число, щелчков с пустыми пробами больше фальстартов
    // (3), ложные подсказки без опции — испорченная строка.
    for (const std::string_view bad : {",0,0,0,2,5,2", ",0,0,0,1,x,2", ",0,0,0,1,5,",
                                       ",1,0,2,1,5,2", ",0,0,0,0,5,0", ",0,0,0,0,0,1"})
        EXPECT_FALSE(parse_run_line(v5_of(line) + std::string(bad) + ",left,0,,0.0000")) << bad;
    // Подсказка — только у смены цвета и у 3D (признаки, версия 8).
    EXPECT_FALSE(parse_run_line(v5_of(run_line(sample())) + ",0,0,0,1,0,0,left,0,,0.0000"));
}

TEST(Runs, PeekCueRoundTripWithAimAngle) {
    // Версия 8 (D-86): признаки у 3D — та же опция cue, ложных и выстрелов
    // после них — в тех же столбцах; угол наводки — и без префайра.
    RunRecord r = sample();
    r.summary.options = preset_options(5, {});
    r.summary.options.cue = true;
    r.summary.cue_false = 2;
    r.summary.cue_false_clicks = 1;
    r.summary.aim_angle_deg = 4.5;
    const std::string line = run_line(r);
    EXPECT_TRUE(v8_of(line).ends_with(",0,0,0,1,2,1,left,0,,0.0000,0,4.50,none")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.cue);
    EXPECT_FALSE(back.options.prefire);
    EXPECT_EQ(back.cue_false, 2);
    EXPECT_EQ(back.cue_false_clicks, 1);
    EXPECT_DOUBLE_EQ(back.aim_angle_deg, 4.5);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    // Без признаков угол у 3D — только с префайром.
    std::string plain = line;
    plain.replace(plain.find(",0,0,0,1,2,1,"), 13, ",0,0,0,0,0,0,");
    EXPECT_FALSE(parse_run_line(plain)) << plain;
}

TEST(Runs, ChoiceRoundTripOldLinesAreWithout) {
    // Версия 6 (D-84): кнопки у смены цвета и ошибок выбора — в конце строки.
    RunRecord r = sample();
    r.summary.options = preset_options(0, {});
    r.summary.options.choice = Buttons::Four;
    r.summary.choice_errors = 2;
    const std::string line = run_line(r);
    EXPECT_TRUE(v6_of(line).ends_with(",0,0,0,0,0,0,color4,2,,0.0000")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_EQ(back.options.choice, Buttons::Four);
    EXPECT_EQ(back.choice_errors, 2);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    EXPECT_EQ(parse_run_line(v5_of(line)).value_or(RunRecord{}).summary.options.choice,
              Buttons::Left)
        << "строка версии 5 — без выбора";
    // Не слово кнопок, не число, ошибок больше промахов (3) вместе со
    // щелчками в пустых пробах, ошибки без выбора — испорченная строка.
    for (const std::string_view bad : {",0,0,0,0,0,0,blue,2", ",0,0,0,0,0,0,color4,x",
                                       ",0,0,0,0,0,0,color4,4", ",0,0,0,0,0,0,left,1"})
        EXPECT_FALSE(parse_run_line(v5_of(line) + std::string(bad) + ",,0.0000")) << bad;
    // Выбор — только у смены цвета.
    EXPECT_FALSE(parse_run_line(v5_of(run_line(sample())) + ",0,0,0,0,0,0,color,0,,0.0000"));
}

TEST(Runs, HardwareRoundTripOldLinesAreWithout) {
    // Версия 6 (D-89): набор оборудования и вычтенная поправка — в конце.
    RunRecord r = sample();
    r.summary.hardware = "LG + G Pro";
    r.summary.correction_ms = 7.5;
    const std::string line = run_line(r);
    EXPECT_TRUE(v6_of(line).ends_with(",left,0,LG + G Pro,7.5000")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_EQ(back.hardware, "LG + G Pro");
    EXPECT_DOUBLE_EQ(back.correction_ms, 7.5);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    EXPECT_EQ(parse_run_line(v5_of(line)).value_or(RunRecord{}).summary.correction_ms, 0.0)
        << "строка версии 5 — без поправки";
    // Не число, вне границ, имя не как пишет программа, поправка без набора.
    const std::string head =
        v6_of(line).substr(0, v6_of(line).size() - std::string_view(",LG + G Pro,7.5000").size());
    for (const std::string_view bad :
         {",LG,x", ",LG,-1.0000", ",LG,999.0000", ", LG,1.0000", ",,2.0000"})
        EXPECT_FALSE(parse_run_line(head + std::string(bad))) << bad;
    EXPECT_TRUE(parse_run_line(head + ",LG,0.0000")) << "набор с нулевой поправкой";
}

TEST(Runs, PrefireRoundTripOldLinesAreWithout) {
    // Версия 7 (D-67): опция префайра и средний угол наводки — в конце
    // строки; строка версии 6 — без префайра.
    RunRecord r = sample();
    r.summary.options = preset_options(9, {});
    r.summary.aim_angle_deg = 3.25;
    const std::string line = run_line(r);
    EXPECT_TRUE(v8_of(line).ends_with(",1,3.25,none")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.prefire);
    EXPECT_DOUBLE_EQ(back.aim_angle_deg, 3.25);
    EXPECT_EQ(run_line({.when = r.when, .summary = back}), line);
    const GameSummary old = parse_run_line(v6_of(line)).value_or(RunRecord{}).summary;
    EXPECT_FALSE(old.options.prefire) << "строка версии 6 — без префайра";
    EXPECT_DOUBLE_EQ(old.aim_angle_deg, 0.0);
    // Флаг не 0/1, угол не число или вне 0…180, угол без опции, префайр не у
    // 3D.
    for (const std::string_view bad :
         {",2,1.00,none", ",1,x,none", ",1,-1.00,none", ",1,181.00,none", ",0,1.00,none"})
        EXPECT_FALSE(parse_run_line(v6_of(line) + std::string(bad))) << bad;
    EXPECT_FALSE(parse_run_line(v6_of(run_line(sample())) + ",1,0.00,none"))
        << "у цели префайра нет";
}

TEST(Runs, DashRoundTripOnlyInTheYard) {
    // Перебежка (D-66) — слово в конце строки версии 7; только на площадке.
    RunRecord r = sample();
    r.summary.options = preset_options(10, {});
    const std::string line = run_line(r);
    EXPECT_TRUE(v8_of(line).ends_with(",0,0.00,run")) << line;
    EXPECT_NE(line.find(",yard,any,1,"), std::string::npos) << line;
    EXPECT_EQ(parse_run_line(line).value_or(RunRecord{}).summary.options.dash, Dash::Run);
    for (const std::string_view bad : {",0,0.00,sprint", ",0,0.00,"})
        EXPECT_FALSE(parse_run_line(v6_of(line) + std::string(bad))) << bad;
    std::string doorway = line;
    doorway.replace(doorway.find(",yard,"), 6, ",doorway,");
    EXPECT_FALSE(parse_run_line(doorway)) << "у прохода перебежки нет";
}

TEST(Runs, WaveRoundTripOnlyInTheYardWithoutDash) {
    // Волна (D-103) — флаг в конце строки версии 9; только на площадке без
    // перебежки, префайра и признаков; строки версий 7 и 8 — без волны.
    RunRecord r = sample();
    r.summary.options = preset_options(11, {});
    const std::string line = run_line(r);
    EXPECT_TRUE(line.ends_with(",0,0.00,none,1,none,0.00,0.00")) << line;
    const GameSummary back = parse_run_line(line).value_or(RunRecord{}).summary;
    EXPECT_TRUE(back.options.wave);
    EXPECT_EQ(back.options.targets, 3);
    EXPECT_FALSE(parse_run_line(v8_of(line)).value_or(RunRecord{}).summary.options.wave);
    EXPECT_FALSE(parse_run_line(v8_of(line) + ",2,none,0.00,0.00")) << "флаг — 0 или 1";
    std::string dash = line;
    dash.replace(dash.find(",none,1"), 7, ",run,1");
    EXPECT_FALSE(parse_run_line(dash)) << "у перебежки волны нет";
    std::string doorway = line;
    doorway.replace(doorway.find(",yard,"), 6, ",doorway,");
    EXPECT_FALSE(parse_run_line(doorway)) << "у прохода волны нет";
    std::string prefire = line;
    prefire.replace(prefire.find(",0,0.00,none,1"), 14, ",1,0.00,none,1");
    EXPECT_FALSE(parse_run_line(prefire)) << "у волны префайра нет";
}

TEST(Runs, StrafeRoundTripWithHoldAndReturn) {
    // Стрейф (D-103) — опция, доля удержания и возврат в конце строки
    // версии 9; только на площадке без перебежки и волны, один противник;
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

TEST(Runs, TargetsAndSpeedupRoundTripOldLinesAreOneTarget) {
    // Версия 3 (D-56, D-57): число целей и ускорение — в конце строки;
    // строка версии 2 — одна цель без ускорения.
    RunRecord r = sample();
    r.summary.options.targets = 4;
    r.summary.options.speedup = true;
    const std::string line = v4_of(run_line(r));
    EXPECT_TRUE(line.ends_with(",800,600,4,1,doorway,any,1")) << line;
    const RunRecord back = parse_run_line(line).value_or(RunRecord{});
    EXPECT_EQ(back.summary.options.targets, 4);
    EXPECT_TRUE(back.summary.options.speedup);
    const std::string v3 = line.substr(0, line.size() - std::string_view(",doorway,any,1").size());
    const std::string v2 = v3.substr(0, v3.size() - std::string_view(",4,1").size());
    const RunRecord old = parse_run_line(v2).value_or(RunRecord{});
    EXPECT_EQ(old.summary.options.targets, 1);
    EXPECT_FALSE(old.summary.options.speedup);
    // Целей вне 1…5, не число, ускорение не 0/1 — испорченная строка.
    for (const std::string_view bad : {",0,1", ",6,1", ",x,1", ",2,2", ",2,"})
        EXPECT_FALSE(parse_run_line(v2 + std::string(bad))) << bad;
}

TEST(Runs, PeekOptionsRoundTripOldLinesAreDoorwayWithWalking) {
    // Версия 4 (D-60, D-61): сцена, дальность и ходьба — в конце строки;
    // строка версии 3 — проход, любая дальность, ходьба — как в наборе.
    RunRecord r = sample();
    MeasureOptions& o = r.summary.options;
    o = preset_options(6, {});
    o.range = Range::Mid;
    o.walking = false;
    o.targets = 2;
    const std::string line = v4_of(run_line(r));
    EXPECT_TRUE(line.ends_with(",800,600,2,0,yard,mid,0")) << line;
    EXPECT_EQ(parse_run_line(line).value_or(RunRecord{}).summary.options, o);
    const std::string v3 = line.substr(0, line.size() - std::string_view(",yard,mid,0").size());
    const MeasureOptions old = parse_run_line(v3).value_or(RunRecord{}).summary.options;
    EXPECT_EQ(old.arena, Arena::Doorway);
    EXPECT_EQ(old.range, Range::Any);
    EXPECT_TRUE(old.walking);
    for (const std::string_view bad : {",room,mid,0", ",yard,close,0", ",yard,mid,2", ",yard,mid,"})
        EXPECT_FALSE(parse_run_line(v3 + std::string(bad))) << bad;
    // Противников больше четырёх у 3D не бывает (D-103): зажатая строка
    // попала бы в чужой набор (AUD-50).
    std::string five = line;
    five.replace(five.find(",2,0,yard"), 9, ",5,0,yard");
    EXPECT_FALSE(parse_run_line(five)) << five;
    // Два прохода (D-66) — слово doors, версия 7.
    o = preset_options(8, {});
    const std::string doors = run_line(r);
    EXPECT_NE(doors.find(",doors,any,1,"), std::string::npos) << doors;
    EXPECT_EQ(parse_run_line(doors).value_or(RunRecord{}).summary.options, o);
}

TEST(Runs, FieldIsWrittenAndOldLinesAre800x600) {
    // Поле замера — в конце строки (D-52); строка версии 1 — без него.
    RunRecord r = sample();
    r.summary.field = {.w = 1920, .h = 1017};
    const std::string line = v4_of(run_line(r));
    EXPECT_TRUE(line.ends_with(",lives,1920,1017,1,0,doorway,any,1")) << line;
    EXPECT_EQ(parse_run_line(line).value_or(RunRecord{}).summary.field, (Field{1920, 1017}));
    const std::string v2 =
        line.substr(0, line.size() - std::string_view(",1,0,doorway,any,1").size());
    EXPECT_EQ(parse_run_line(v2).value_or(RunRecord{}).summary.field, (Field{1920, 1017}));
    const std::string v1 = v2.substr(0, v2.size() - std::string_view(",1920,1017").size());
    const auto old = parse_run_line(v1);
    ASSERT_TRUE(old.has_value());
    EXPECT_EQ(old.value_or(RunRecord{}).summary.field, Field{});
    // Поле меньше 800×600, больше предела или не число — испорченная строка.
    for (const std::string_view bad : {",799,600", ",800,599", ",99999,600", ",800,x", ",,600"})
        EXPECT_FALSE(parse_run_line(v1 + std::string(bad))) << bad;
}

TEST(Runs, OldHeaderIsUpgradedLinesKept) {
    const std::string old_line =
        "2026-10-16,09:05:07,1,target,click,left,0,grow,0,40,1000,lives,"
        "15,60,10,1,1,0,0,0,1,100.00,50.00,300.00,300.00,1000,lives";
    const std::string v1 = std::string(kRunsVersionLineV1) + "\r\n" + std::string(kRunsHeaderV1) +
                           "\r\n" + old_line + "\r\n";
    const std::optional<std::string> up = upgrade_runs_header(v1, "\r\n");
    ASSERT_TRUE(up.has_value());
    EXPECT_EQ(up.value_or(""), std::string(kRunsVersionLine) + "\r\n" + std::string(kRunsHeader) +
                                   "\r\n" + old_line + "\r\n");
    std::size_t skipped = 0;
    EXPECT_EQ(read_runs(up.value_or(""), &skipped).size(), 1U);
    EXPECT_EQ(skipped, 0U);
    const std::string v2 = std::string(kRunsVersionLineV2) + "\n" + std::string(kRunsHeaderV2) +
                           "\n" + old_line + ",800,600\n";
    const std::optional<std::string> up2 = upgrade_runs_header(v2, "\n");
    ASSERT_TRUE(up2.has_value());
    EXPECT_TRUE(up2.value_or("").starts_with(std::string(kRunsVersionLine) + "\n" +
                                             std::string(kRunsHeader) + "\n"));
    EXPECT_EQ(read_runs(up2.value_or("")).size(), 1U);
    const std::string v3 = std::string(kRunsVersionLineV3) + "\n" + std::string(kRunsHeaderV3) +
                           "\n" + old_line + ",800,600,1,0\n";
    const std::optional<std::string> up3 = upgrade_runs_header(v3, "\n");
    ASSERT_TRUE(up3.has_value());
    EXPECT_TRUE(up3.value_or("").starts_with(std::string(kRunsVersionLine) + "\n" +
                                             std::string(kRunsHeader) + "\n"));
    EXPECT_EQ(read_runs(up3.value_or("")).size(), 1U);
    const std::string v4 = std::string(kRunsVersionLineV4) + "\n" + std::string(kRunsHeaderV4) +
                           "\n" + old_line + ",800,600,1,0,doorway,any,1\n";
    const std::optional<std::string> up4 = upgrade_runs_header(v4, "\n");
    ASSERT_TRUE(up4.has_value());
    EXPECT_TRUE(up4.value_or("").starts_with(std::string(kRunsVersionLine) + "\n" +
                                             std::string(kRunsHeader) + "\n"));
    EXPECT_EQ(read_runs(up4.value_or("")).size(), 1U);
    const std::string v5 = std::string(kRunsVersionLineV5) + "\n" + std::string(kRunsHeaderV5) +
                           "\n" + old_line +
                           ",800,600,1,0,doorway,any,1,300.00,300.00,0,0.00,0.0000\n";
    const std::optional<std::string> up5 = upgrade_runs_header(v5, "\n");
    ASSERT_TRUE(up5.has_value());
    EXPECT_TRUE(up5.value_or("").starts_with(std::string(kRunsVersionLine) + "\n" +
                                             std::string(kRunsHeader) + "\n"));
    EXPECT_EQ(read_runs(up5.value_or("")).size(), 1U);
    const std::string v6 = std::string(kRunsVersionLineV6) + "\n" + std::string(kRunsHeaderV6) +
                           "\n" + v6_of(run_line(sample())) + "\n";
    const std::optional<std::string> up6 = upgrade_runs_header(v6, "\n");
    ASSERT_TRUE(up6.has_value());
    EXPECT_EQ(up6.value_or(""), std::string(kRunsVersionLine) + "\n" + std::string(kRunsHeader) +
                                    "\n" + v6_of(run_line(sample())) + "\n");
    EXPECT_EQ(read_runs(up6.value_or("")).size(), 1U);
    // Версии 7 и 8 — одни столбцы, строки — без волны (D-103).
    for (const std::string_view version : {kRunsVersionLineV7, kRunsVersionLineV8}) {
        const std::string old = std::string(version) + "\n" + std::string(kRunsHeaderV8) + "\n" +
                                v8_of(run_line(sample())) + "\n";
        const std::optional<std::string> upgraded = upgrade_runs_header(old, "\n");
        ASSERT_TRUE(upgraded.has_value()) << version;
        EXPECT_EQ(upgraded.value_or(""), std::string(kRunsVersionLine) + "\n" +
                                             std::string(kRunsHeader) + "\n" +
                                             v8_of(run_line(sample())) + "\n");
        EXPECT_EQ(read_runs(upgraded.value_or("")).size(), 1U) << version;
    }
    EXPECT_FALSE(upgrade_runs_header(runs_file_header("\n"), "\n")) << "уже версия 9";
    EXPECT_FALSE(upgrade_runs_header("", "\n"));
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
