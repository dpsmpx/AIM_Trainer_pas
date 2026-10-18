// Конструктор «Своего набора» (D-37): какие строки действуют, переключатели
// и шаги в границах, подписи, набор того же вида для превью.

#include "core/measure.h"

#include <gtest/gtest.h>

#include "core/rules.h"

namespace aim::core {
namespace {

TEST(Constructor, RowsApplyLikeNormalized) {
    MeasureOptions o;
    for (int r = 0; r < kOptionRows; ++r)
        EXPECT_TRUE(option_applies(o, static_cast<OptionRow>(r))) << "у цели со щелчком — все";
    o.action = Action::Hover;
    EXPECT_FALSE(option_applies(o, OptionRow::Buttons)) << "наведение — без кнопок";
    EXPECT_FALSE(option_applies(o, OptionRow::Bombs)) << "и без бомб";
    EXPECT_TRUE(option_applies(o, OptionRow::Moving));
    o.stimulus = Stimulus::Screen;
    for (const OptionRow row :
         {OptionRow::Action, OptionRow::Buttons, OptionRow::Moving, OptionRow::Appear,
          OptionRow::Bombs, OptionRow::Size, OptionRow::Lifetime})
        EXPECT_FALSE(option_applies(o, row)) << "смена цвета — без цели";
    EXPECT_TRUE(option_applies(o, OptionRow::Ending));
    EXPECT_TRUE(option_applies(o, OptionRow::Amount));
}

TEST(Constructor, TogglesFlipAndKeepTheRest) {
    MeasureOptions o;
    o.target_size = 30;
    toggle_option(o, OptionRow::Stimulus);
    EXPECT_EQ(o.stimulus, Stimulus::Screen);
    toggle_option(o, OptionRow::Stimulus);
    EXPECT_EQ(o.stimulus, Stimulus::Peek) << "третье значение — 3D (D-58)";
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
    EXPECT_EQ(combo_name(o), "Свой набор");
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
