// Конструктор «Своего набора» (D-37): какие строки действуют, переключатели
// и шаги в границах, подписи, набор того же вида для превью.

#include "core/measure.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/rules.h"

namespace aim::core {
namespace {

TEST(Constructor, RowsApplyLikeNormalized) {
    MeasureOptions o;
    for (int r = 0; r < kOptionRows; ++r) {
        const auto row = static_cast<OptionRow>(r);
        const bool only_3d = row == OptionRow::Arena || row == OptionRow::Range ||
                             row == OptionRow::Dash || row == OptionRow::Walking ||
                             row == OptionRow::Prefire;
        const bool only_screen = row == OptionRow::Catch || row == OptionRow::Cue;
        EXPECT_EQ(option_applies(o, row), !only_3d && !only_screen)
            << "у цели со щелчком — все, кроме 3D и смены цвета";
    }
    o.action = Action::Hover;
    EXPECT_FALSE(option_applies(o, OptionRow::Buttons)) << "наведение — без кнопок";
    EXPECT_FALSE(option_applies(o, OptionRow::Bombs)) << "и без бомб";
    EXPECT_TRUE(option_applies(o, OptionRow::Moving));
    o.stimulus = Stimulus::Screen;
    for (const OptionRow row : {OptionRow::Action, OptionRow::Moving, OptionRow::Appear,
                                OptionRow::Bombs, OptionRow::Size, OptionRow::Lifetime})
        EXPECT_FALSE(option_applies(o, row)) << "смена цвета — без цели";
    EXPECT_TRUE(option_applies(o, OptionRow::Buttons)) << "выбор кнопки (D-84)";
    EXPECT_TRUE(option_applies(o, OptionRow::Ending));
    EXPECT_TRUE(option_applies(o, OptionRow::Amount));
}

TEST(Constructor, CatchTrialsOnlyOnScreenKeyOnlyWhenOn) {
    // Пустые пробы (D-83): строка — только у смены цвета, сразу под
    // стимулом; в ключе — только когда включены: ключи прежних наборов те же.
    MeasureOptions o = preset_options(0, {});
    const std::string plain = options_key(o);
    EXPECT_EQ(shown_rows(o),
              (std::vector<OptionRow>{OptionRow::Stimulus, OptionRow::Buttons, OptionRow::Catch,
                                      OptionRow::Cue, OptionRow::Ending, OptionRow::Amount}));
    EXPECT_TRUE(option_toggles(OptionRow::Catch));
    EXPECT_EQ(option_value(o, OptionRow::Catch), "нет");
    toggle_option(o, OptionRow::Catch);
    EXPECT_TRUE(o.catch_trials);
    EXPECT_EQ(options_key(o), plain + ";catch");
    EXPECT_FALSE(preset_index(o).has_value()) << "не «Реакция на цвет» — свой набор";
    EXPECT_EQ(preset_like(o), 0);
    EXPECT_EQ(describe(o).at(1), "Пустые пробы: да");
    EXPECT_NE(describe_short(o).find("пустые пробы"), std::string::npos);
    // У цели и 3D пустых проб нет: опция сбрасывается, ключ прежний.
    for (const int preset : {1, 5}) {
        MeasureOptions other = preset_options(preset, {});
        const std::string key = options_key(other);
        other.catch_trials = true;
        EXPECT_FALSE(normalized(other).catch_trials);
        EXPECT_EQ(options_key(other), key);
        EXPECT_FALSE(option_applies(other, OptionRow::Catch));
    }
}

TEST(Constructor, CueOnlyOnScreenKeyOnlyWhenOn) {
    // Подсказка (D-86): строка — только у смены цвета, под пустыми пробами;
    // в ключе — только когда включена, после пустых проб.
    MeasureOptions o = preset_options(0, {});
    const std::string plain = options_key(o);
    EXPECT_TRUE(option_toggles(OptionRow::Cue));
    EXPECT_EQ(option_value(o, OptionRow::Cue), "нет");
    toggle_option(o, OptionRow::Cue);
    EXPECT_TRUE(o.cue);
    EXPECT_EQ(options_key(o), plain + ";cue");
    EXPECT_FALSE(preset_index(o).has_value()) << "не «Реакция на цвет» — свой набор";
    EXPECT_EQ(describe(o).at(1), "Подсказка: да");
    EXPECT_NE(describe_short(o).find("подсказка"), std::string::npos);
    toggle_option(o, OptionRow::Catch);
    EXPECT_EQ(options_key(o), plain + ";catch;cue");
    // У цели подсказки нет: опция сбрасывается, ключ прежний.
    MeasureOptions target = preset_options(1, {});
    const std::string key = options_key(target);
    target.cue = true;
    EXPECT_FALSE(normalized(target).cue);
    EXPECT_EQ(options_key(target), key);
    EXPECT_FALSE(option_applies(target, OptionRow::Cue));
    // У 3D та же опция — признаки перед выходом (D-86): ключ — с ней.
    MeasureOptions peek = preset_options(5, {});
    const std::string peek_key = options_key(peek);
    EXPECT_TRUE(option_applies(peek, OptionRow::Cue));
    EXPECT_EQ(option_label(peek, OptionRow::Cue), "Признаки");
    toggle_option(peek, OptionRow::Cue);
    EXPECT_TRUE(normalized(peek).cue);
    EXPECT_EQ(options_key(peek), peek_key + ";cue");
    EXPECT_FALSE(preset_index(peek).has_value());
    const std::vector<std::string> lines = describe(peek);
    EXPECT_NE(std::ranges::find(lines, "Признаки: да"), lines.end());
    EXPECT_NE(describe_short(peek).find("признаки"), std::string::npos);
}

TEST(Presets, SumOfBaseAndPresetIsThePreset) {
    // Сумма заготовок (D-92): одна — она сама; основа стимула и заготовка —
    // заготовка (каждое её отличие переносится: новое поле опций — в
    // each_option).
    EXPECT_FALSE(preset_sum({}));
    for (int i = 0; i < kPresetCount; ++i) {
        const std::vector<int> one{i};
        const std::vector<int> two{preset_base(preset_options(i, {}).stimulus), i};
        EXPECT_EQ(preset_sum(one), preset_options(i, {})) << i;
        EXPECT_EQ(preset_sum(two), preset_options(i, {})) << i;
        EXPECT_TRUE(preset_fits(two, i));
    }
}

TEST(Presets, FitWhenSameStimulusAndNoConflict) {
    const auto fits = [](std::vector<int> marks, int i) { return preset_fits(marks, i); };
    // «Два прохода» + «Префайр» — да; + «Дальность» и «Перебежка» — нет:
    // другая сцена; «Дальность» + «Перебежка» — да (площадка у обеих).
    EXPECT_TRUE(fits({8}, 9));
    EXPECT_FALSE(fits({8}, 6));
    EXPECT_FALSE(fits({8, 9}, 10));
    EXPECT_TRUE(fits({6}, 10));
    EXPECT_TRUE(fits({10}, 9)) << "перебежка с префайром";
    // Другой стимул — нет; уже отмеченная и первая — да.
    EXPECT_FALSE(fits({1}, 0));
    EXPECT_FALSE(fits({5}, 1));
    EXPECT_FALSE(fits({0}, 7));
    EXPECT_TRUE(fits({}, 7));
    EXPECT_TRUE(fits({7}, 7));
    // «Две кнопки» + «Флик» — да; у «Слежения» кнопок нет, и жизнь цели у
    // него с «Фликом» спорит.
    EXPECT_TRUE(fits({2}, 4));
    EXPECT_FALSE(fits({3}, 2));
    EXPECT_FALSE(fits({3}, 4));
    const MeasureOptions flick_two = preset_sum(std::vector<int>{2, 4}).value_or(MeasureOptions{});
    EXPECT_EQ(flick_two.buttons, Buttons::Two);
    EXPECT_FALSE(flick_two.grows);
    EXPECT_EQ(flick_two.lifetime_ms, preset_options(4, {}).lifetime_ms);
    // Порядок — по отметке: первая задаёт всё, следующие — отличия.
    EXPECT_EQ(preset_sum(std::vector<int>{9, 8}), preset_sum(std::vector<int>{8, 9}));
}

TEST(Constructor, ChoiceOnlyOnScreenKeyOnlyWhenOn) {
    // Выбор кнопки (D-84): «Кнопки» у смены цвета — своё поле choice, по
    // кругу «любая», по цвету, 4 по цвету; в ключе — только не «любая».
    MeasureOptions o = preset_options(0, {});
    const std::string plain = options_key(o);
    EXPECT_EQ(option_value(o, OptionRow::Buttons), "любая");
    toggle_option(o, OptionRow::Buttons);
    EXPECT_EQ(o.choice, Buttons::Two);
    EXPECT_EQ(o.buttons, Buttons::Left) << "кнопки цели не тронуты";
    EXPECT_EQ(option_value(o, OptionRow::Buttons), "по цвету сигнала");
    EXPECT_EQ(options_key(o), plain + ";choice=color");
    EXPECT_EQ(describe(o).at(1), "Кнопки: по цвету сигнала");
    EXPECT_NE(describe_short(o).find("по цвету"), std::string::npos);
    EXPECT_EQ(target_rules(o).colors, 2);
    EXPECT_FALSE(preset_index(o).has_value());
    EXPECT_EQ(preset_like(o), 0);
    toggle_option(o, OptionRow::Buttons);
    EXPECT_EQ(options_key(o), plain + ";choice=color4");
    EXPECT_EQ(target_rules(o).colors, 4);
    toggle_option(o, OptionRow::Buttons);
    EXPECT_EQ(o.choice, Buttons::Left);
    // Скрытые кнопки цели у смены цвета (сценарий из «Двух кнопок») ни
    // ключ, ни замер не меняют.
    o.buttons = Buttons::Two;
    EXPECT_EQ(options_key(o), plain);
    EXPECT_EQ(target_rules(o).colors, 1);
    // У цели и 3D выбора нет: опция сбрасывается, ключ прежний.
    for (const int preset : {1, 5}) {
        MeasureOptions other = preset_options(preset, {});
        const std::string key = options_key(other);
        other.choice = Buttons::Four;
        EXPECT_EQ(normalized(other).choice, Buttons::Left);
        EXPECT_EQ(options_key(other), key);
    }
}

TEST(Constructor, SoundIsSignalWithoutTargetOptions) {
    // Звук (D-85): только окончание; опции цели и смены цвета сброшены.
    MeasureOptions o = preset_options(7, {});
    EXPECT_EQ(o.stimulus, Stimulus::Sound);
    EXPECT_EQ(options_key(o), "sound;time=60");
    EXPECT_EQ(preset_like(o), 7);
    EXPECT_EQ(describe(o).at(0), "Стимул: звук");
    EXPECT_EQ(describe_short(o), "звук, 60 с");
    EXPECT_EQ(option_value(o, OptionRow::Stimulus), "звук");
    o.cue = true;
    o.catch_trials = true;
    o.choice = Buttons::Two;
    o.buttons = Buttons::Four;
    o.target_size = 70;
    EXPECT_EQ(options_key(o), "sound;time=60");
    EXPECT_EQ(normalized(o), normalized(preset_options(7, {})));
    EXPECT_TRUE(is_signal(Stimulus::Sound));
}

TEST(Constructor, PeekRowsAndShownOrder) {
    // 3D (D-61): сцена, ходьба, противников сразу; дальность — только на
    // площадке. Конструктор показывает только действующие строки подряд.
    MeasureOptions o;
    o.stimulus = Stimulus::Peek;
    const std::vector<OptionRow> doorway = shown_rows(o);
    EXPECT_EQ(doorway,
              (std::vector<OptionRow>{OptionRow::Stimulus, OptionRow::Arena, OptionRow::Moving,
                                      OptionRow::Lifetime, OptionRow::Targets, OptionRow::Walking,
                                      OptionRow::Prefire, OptionRow::Cue, OptionRow::Ending,
                                      OptionRow::Amount, OptionRow::Speedup}));
    EXPECT_FALSE(shown_row(o, OptionRow::Range));
    o.arena = Arena::Yard;
    EXPECT_EQ(shown_row(o, OptionRow::Range), 2) << "сразу под сценой";
    EXPECT_EQ(shown_row(o, OptionRow::Dash), 3) << "противник — под дальностью (D-66)";
    EXPECT_EQ(shown_row(o, OptionRow::Walking), 7);
    // «Противник» по кругу: выходит, волной, стрейф шагом и бегом (D-103),
    // перебегает шагом, бегом, с ножом; у перебежки нет движения и «На
    // виду» — бег сам задаёт, сколько противник на виду.
    EXPECT_EQ(option_label(o, OptionRow::Dash), "Противник");
    EXPECT_EQ(option_value(o, OptionRow::Dash), "выходит");
    toggle_option(o, OptionRow::Dash);
    EXPECT_TRUE(o.wave);
    EXPECT_EQ(o.dash, Dash::None);
    EXPECT_EQ(option_value(o, OptionRow::Dash), "волной");
    EXPECT_TRUE(shown_row(o, OptionRow::Lifetime));
    EXPECT_FALSE(shown_row(o, OptionRow::Prefire)) << "у волны нет префайра и признаков";
    EXPECT_FALSE(shown_row(o, OptionRow::Cue));
    for (const Strafe st : {Strafe::Walk, Strafe::Run}) {
        toggle_option(o, OptionRow::Dash);
        EXPECT_EQ(o.strafe, st);
        EXPECT_FALSE(o.wave);
        EXPECT_EQ(o.dash, Dash::None);
        EXPECT_TRUE(shown_row(o, OptionRow::Lifetime));
        EXPECT_FALSE(shown_row(o, OptionRow::Moving)) << "стрейф — сам по себе движение";
        EXPECT_FALSE(shown_row(o, OptionRow::Targets)) << "противник один";
        EXPECT_FALSE(shown_row(o, OptionRow::Prefire));
        EXPECT_FALSE(shown_row(o, OptionRow::Cue));
    }
    EXPECT_EQ(option_value(o, OptionRow::Dash), "стрейф бегом");
    o.targets = 3;
    o.prefire = true;
    EXPECT_EQ(normalized(o).targets, 1);
    EXPECT_FALSE(normalized(o).prefire);
    EXPECT_EQ(options_key(o), "peek;still;life=1000;yard;lives=15;strafe=run");
    o.targets = 1;
    o.prefire = false;
    for (const Dash d : {Dash::Walk, Dash::Run, Dash::Knife}) {
        toggle_option(o, OptionRow::Dash);
        EXPECT_EQ(o.dash, d);
        EXPECT_FALSE(o.wave);
        EXPECT_EQ(o.strafe, Strafe::None);
        EXPECT_FALSE(shown_row(o, OptionRow::Moving));
        EXPECT_FALSE(shown_row(o, OptionRow::Lifetime));
    }
    o.moving = true;
    o.lifetime_ms = 700;
    EXPECT_FALSE(normalized(o).moving);
    EXPECT_EQ(normalized(o).lifetime_ms, MeasureOptions{}.lifetime_ms);
    EXPECT_EQ(options_key(o), "peek;still;life=1000;yard;lives=15;dash=knife");
    toggle_option(o, OptionRow::Dash);
    EXPECT_EQ(o.dash, Dash::None);
    EXPECT_FALSE(o.wave);
    o.moving = false;
    o.lifetime_ms = MeasureOptions{}.lifetime_ms;
    // Сцена по кругу: проход, площадка, два прохода (D-66), круг и здание
    // (D-103); у двух проходов дальности нет, у круга нет ещё префайра и
    // признаков.
    o.dash = Dash::Run;
    toggle_option(o, OptionRow::Arena);
    EXPECT_EQ(o.arena, Arena::Doors);
    EXPECT_FALSE(shown_row(o, OptionRow::Range));
    EXPECT_FALSE(shown_row(o, OptionRow::Dash));
    EXPECT_EQ(normalized(o).dash, Dash::None) << "перебежка — только на площадке";
    o.dash = Dash::None;
    EXPECT_EQ(shown_rows(o), doorway);
    toggle_option(o, OptionRow::Arena);
    EXPECT_EQ(o.arena, Arena::Ring);
    EXPECT_EQ(option_value(o, OptionRow::Arena), "круг");
    EXPECT_FALSE(shown_row(o, OptionRow::Range));
    EXPECT_FALSE(shown_row(o, OptionRow::Prefire));
    EXPECT_FALSE(shown_row(o, OptionRow::Cue));
    o.prefire = true;
    o.cue = true;
    EXPECT_FALSE(normalized(o).prefire) << "у круга места выхода не отмечаются";
    EXPECT_FALSE(normalized(o).cue) << "шаги у круга — всегда, без опции";
    EXPECT_EQ(options_key(o), "peek;still;life=1000;ring;lives=15");
    o.prefire = false;
    o.cue = false;
    toggle_option(o, OptionRow::Arena);
    EXPECT_EQ(o.arena, Arena::Facade);
    EXPECT_EQ(option_value(o, OptionRow::Arena), "здание");
    EXPECT_FALSE(shown_row(o, OptionRow::Range));
    EXPECT_TRUE(shown_row(o, OptionRow::Prefire)) << "окно выхода можно отметить";
    EXPECT_EQ(options_key(o), "peek;still;life=1000;facade;lives=15");
    toggle_option(o, OptionRow::Arena);
    EXPECT_EQ(o.arena, Arena::Doorway);
    o.arena = Arena::Yard;
    for (const Range r : {Range::Near, Range::Mid, Range::Far, Range::Any}) {
        toggle_option(o, OptionRow::Range);
        EXPECT_EQ(o.range, r) << "дальность — по кругу";
    }
    toggle_option(o, OptionRow::Walking);
    EXPECT_FALSE(o.walking);
    // Пять целей у цели — у 3D видно четыре (D-103): с ними пойдёт замер.
    o.targets = kMaxTargets;
    EXPECT_EQ(option_value(o, OptionRow::Targets), "4");
    step_option(o, OptionRow::Targets, -1);
    EXPECT_EQ(o.targets, 3) << "«−» — от того, что видно";
    // Не больше строк, чем помещается в конструктор.
    for (const Stimulus st : {Stimulus::Target, Stimulus::Screen, Stimulus::Peek})
        for (const Arena a : {Arena::Doorway, Arena::Yard, Arena::Doors}) {
            MeasureOptions any;
            any.stimulus = st;
            any.arena = a;
            EXPECT_LE(shown_rows(any).size(), static_cast<std::size_t>(kShownRowsMax));
        }
}

TEST(Constructor, PeekOptionsNormalizedAndKeyed) {
    // Прочее 3D не берёт; у прохода дальность — любая; ключ набора прежнего
    // 3D (проход, по одному, с ходьбой) не меняется (D-61).
    MeasureOptions o = preset_options(5, {});
    EXPECT_EQ(options_key(o), "peek;still;life=1000;lives=15");
    o.range = Range::Far;
    o.targets = 5;
    EXPECT_EQ(normalized(o).range, Range::Any) << "у прохода — любая";
    EXPECT_EQ(normalized(o).targets, kMaxEnemies);
    o.arena = Arena::Yard;
    o.walking = false;
    EXPECT_EQ(options_key(normalized(o)),
              "peek;still;life=1000;yard;range=far;nowalk;lives=15;targets=4");
    MeasureOptions target = o;
    target.stimulus = Stimulus::Target;
    const MeasureOptions n = normalized(target);
    EXPECT_EQ(n.arena, Arena::Doorway) << "у цели опций 3D нет";
    EXPECT_EQ(n.range, Range::Any);
    EXPECT_TRUE(n.walking);
    const MeasureOptions range = preset_options(6, {});
    EXPECT_EQ(range.arena, Arena::Yard);
    EXPECT_EQ(range.range, Range::Any);
    EXPECT_EQ(range.targets, 1);
    EXPECT_TRUE(range.walking);
    EXPECT_EQ(preset_index(range), 6);
    // Два прохода (D-66): слово сцены в ключе, дальности нет.
    MeasureOptions doors = preset_options(8, {});
    EXPECT_EQ(doors.arena, Arena::Doors);
    EXPECT_EQ(options_key(doors), "peek;still;life=1000;doors;lives=15");
    EXPECT_EQ(preset_index(doors), 8);
    EXPECT_EQ(preset_like(doors), 8);
    doors.range = Range::Near;
    EXPECT_EQ(normalized(doors).range, Range::Any) << "у двух проходов — любая";
    EXPECT_EQ(parse_arena(arena_word(Arena::Doors)), Arena::Doors);
    EXPECT_EQ(preset_like(o), 6);
    // Волна (D-103): «;wave» в конце ключа; только на площадке без
    // перебежки; префайра и признаков у неё нет.
    MeasureOptions wave = preset_options(11, {});
    EXPECT_TRUE(wave.wave);
    EXPECT_EQ(options_key(wave), "peek;still;life=2500;yard;range=mid;lives=15;targets=3;wave");
    EXPECT_EQ(preset_index(wave), 11);
    EXPECT_EQ(preset_like(wave), 11);
    wave.prefire = true;
    wave.cue = true;
    EXPECT_FALSE(normalized(wave).prefire);
    EXPECT_FALSE(normalized(wave).cue);
    wave.dash = Dash::Run;
    EXPECT_FALSE(normalized(wave).wave) << "перебежка — без волны";
    wave.dash = Dash::None;
    wave.arena = Arena::Doors;
    EXPECT_FALSE(normalized(wave).wave) << "волна — только на площадке";
    wave.stimulus = Stimulus::Target;
    EXPECT_FALSE(normalized(wave).wave);
}

TEST(Constructor, TogglesFlipAndKeepTheRest) {
    MeasureOptions o;
    o.target_size = 30;
    toggle_option(o, OptionRow::Stimulus);
    EXPECT_EQ(o.stimulus, Stimulus::Screen);
    toggle_option(o, OptionRow::Stimulus);
    EXPECT_EQ(o.stimulus, Stimulus::Peek) << "третье значение — 3D (D-58)";
    toggle_option(o, OptionRow::Stimulus);
    EXPECT_EQ(o.stimulus, Stimulus::Sound) << "четвёртое — звук (D-85)";
    toggle_option(o, OptionRow::Stimulus);
    EXPECT_EQ(o.stimulus, Stimulus::Target);
    EXPECT_EQ(o.target_size, 30) << "опции цели не теряются, пока стимул — цвет";
    toggle_option(o, OptionRow::Action);
    toggle_option(o, OptionRow::Buttons);
    toggle_option(o, OptionRow::Moving);
    toggle_option(o, OptionRow::Appear);
    toggle_option(o, OptionRow::Bombs);
    toggle_option(o, OptionRow::Ending);
    EXPECT_EQ(o.action, Action::Hover);
    EXPECT_EQ(o.buttons, Buttons::Two);
    EXPECT_TRUE(o.moving);
    EXPECT_FALSE(o.grows);
    EXPECT_FALSE(o.bombs);
    EXPECT_EQ(o.ending, Ending::Time);
    EXPECT_TRUE(option_toggles(OptionRow::Ending));
    EXPECT_FALSE(option_toggles(OptionRow::Size));
}

TEST(Constructor, StepsStayInBounds) {
    MeasureOptions o;
    step_option(o, OptionRow::Size, 1);
    EXPECT_EQ(o.target_size, 42);
    step_option(o, OptionRow::Size, 100);
    EXPECT_EQ(o.target_size, kMaxTargetSize);
    step_option(o, OptionRow::Lifetime, -3);
    EXPECT_EQ(o.lifetime_ms, 700);
    step_option(o, OptionRow::Lifetime, -100);
    EXPECT_EQ(o.lifetime_ms, kMinLifetimeMs);
    step_option(o, OptionRow::Amount, -100);
    EXPECT_EQ(o.lives, kMinLives) << "по жизням — жизни";
    o.ending = Ending::Time;
    step_option(o, OptionRow::Amount, 2);
    EXPECT_EQ(o.duration_s, 80) << "по времени — секунды, по 10";
    step_option(o, OptionRow::Amount, 100);
    EXPECT_EQ(o.duration_s, kMaxDurationS);
    EXPECT_EQ(o.lives, kMinLives);
}

TEST(Constructor, LabelsAndValues) {
    MeasureOptions o;
    EXPECT_EQ(option_label(o, OptionRow::Amount), "Жизни");
    EXPECT_EQ(option_value(o, OptionRow::Amount), "15");
    EXPECT_EQ(option_value(o, OptionRow::Size), "40 px");
    EXPECT_EQ(option_value(o, OptionRow::Appear), "рост и сжатие");
    o.ending = Ending::Time;
    EXPECT_EQ(option_label(o, OptionRow::Amount), "Время замера");
    EXPECT_EQ(option_value(o, OptionRow::Amount), "60 с");
    o.stimulus = Stimulus::Screen;
    EXPECT_EQ(option_value(o, OptionRow::Stimulus), "смена цвета окна");
}

TEST(Constructor, PresetLikeForPreview) {
    for (int i = 0; i < kPresetCount; ++i)
        EXPECT_EQ(preset_like(preset_options(i, {})), i);
    MeasureOptions o;
    o.moving = true;  // движение со щелчком — не набор
    EXPECT_FALSE(preset_index(o));
    EXPECT_EQ(preset_like(o), 1);
    o.buttons = Buttons::Two;
    EXPECT_EQ(preset_like(o), 2);
    o.buttons = Buttons::Four;
    EXPECT_EQ(preset_like(o), 2) << "четыре кнопки — превью «Двух кнопок»";
    EXPECT_FALSE(preset_index(o));
    o.action = Action::Hover;
    o.grows = true;
    EXPECT_EQ(preset_like(o), 3);
}

TEST(Constructor, ButtonsCycleThroughFour) {
    MeasureOptions o;
    toggle_option(o, OptionRow::Buttons);
    EXPECT_EQ(o.buttons, Buttons::Two);
    EXPECT_EQ(option_value(o, OptionRow::Buttons), "по цвету цели");
    toggle_option(o, OptionRow::Buttons);
    EXPECT_EQ(o.buttons, Buttons::Four);
    EXPECT_EQ(option_value(o, OptionRow::Buttons), "4 по цвету цели");
    EXPECT_EQ(target_rules(o).colors, 4);
    EXPECT_EQ(target_rules(o).top_reserve, kDualTopReserve);
    toggle_option(o, OptionRow::Buttons);
    EXPECT_EQ(o.buttons, Buttons::Left);
    EXPECT_EQ(target_rules(o).colors, 1);
}

TEST(Constructor, FourButtonsKeyIsNewOthersKept) {
    MeasureOptions o;
    const std::string left = options_key(o);
    o.buttons = Buttons::Two;
    const std::string two = options_key(o);
    o.buttons = Buttons::Four;
    const std::string four = options_key(o);
    EXPECT_NE(four, two);
    EXPECT_NE(four, left);
    EXPECT_NE(four.find(";color4;"), std::string::npos) << four;
    EXPECT_NE(two.find(";color;"), std::string::npos) << "ключ двух кнопок прежний: " << two;
    o.action = Action::Hover;
    EXPECT_EQ(normalized(o).buttons, Buttons::Left) << "наведение — без кнопок";
    for (const Buttons b : {Buttons::Left, Buttons::Two, Buttons::Four})
        EXPECT_EQ(parse_buttons(buttons_word(b)), b);
    EXPECT_FALSE(parse_buttons("color5"));
}

TEST(Constructor, TargetsAndSpeedup) {
    // D-56, D-57: число целей — «−»/«+» от 1 до 5, ускорение — только по
    // жизням; ключ прежних наборов не меняется.
    MeasureOptions o;
    const std::string plain = options_key(o);
    EXPECT_EQ(plain.find("targets"), std::string::npos);
    EXPECT_FALSE(option_toggles(OptionRow::Targets));
    step_option(o, OptionRow::Targets, 10);
    EXPECT_EQ(o.targets, kMaxTargets);
    step_option(o, OptionRow::Targets, -10);
    EXPECT_EQ(o.targets, kMinTargets);
    o.targets = 3;
    toggle_option(o, OptionRow::Speedup);
    EXPECT_TRUE(o.speedup);
    EXPECT_EQ(options_key(o), plain + ";targets=3;speedup");
    EXPECT_FALSE(preset_index(o)) << "три цели — «Свой набор»";
    EXPECT_TRUE(option_applies(o, OptionRow::Speedup));
    o.ending = Ending::Time;
    EXPECT_FALSE(option_applies(o, OptionRow::Speedup));
    EXPECT_FALSE(normalized(o).speedup) << "по времени — без ускорения";
    EXPECT_EQ(normalized(o).targets, 3);
    o.stimulus = Stimulus::Screen;
    EXPECT_FALSE(option_applies(o, OptionRow::Targets));
    EXPECT_EQ(normalized(o).targets, 1);
    MeasureOptions bad;
    bad.targets = 9;
    EXPECT_EQ(reset_out_of_range(bad), 1);
    EXPECT_EQ(bad.targets, 1);
}

TEST(Constructor, OutOfRangeFromFileGoesToDefault) {
    MeasureOptions o;
    o.target_size = 7;
    o.lifetime_ms = 99'999;
    o.lives = 0;
    o.duration_s = 61;  // не ступень, но в границах — оставить
    EXPECT_EQ(reset_out_of_range(o), 3);
    EXPECT_EQ(o, (MeasureOptions{.duration_s = 61}));
}

}  // namespace
}  // namespace aim::core
