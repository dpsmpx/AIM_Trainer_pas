// Адаптивные упражнения (D-100): значения ступеней по шагу опции и
// порядку слов, правило в границах, «лесенка» 2-вниз-1-вверх.

#include "core/adaptive.h"

#include <gtest/gtest.h>

#include <vector>

#include "core/scenarios.h"

namespace aim::core {
namespace {

std::vector<int> values(const Adaptation& a) {
    std::vector<int> out;
    for (int step = 1; step <= a.steps; ++step)
        out.push_back(adapt_value(a, step));
    return out;
}

TEST(Adaptive, KeysAndRows) {
    for (int i = 0; i < kAdaptOptions; ++i) {
        const auto o = static_cast<AdaptOption>(i);
        EXPECT_EQ(parse_adapt_key(adapt_key(o)), o);
        // Ключ — тот же, что у опции в файле сценария.
        MeasureOptions m;
        EXPECT_TRUE(apply_option(adapt_key(o), adapt_word(o, adapt_limits(o).min), m).has_value())
            << adapt_key(o);
    }
    EXPECT_EQ(parse_adapt_key("stimulus"), std::nullopt);
    EXPECT_EQ(adapt_row(AdaptOption::Lifetime), OptionRow::Lifetime);
    EXPECT_EQ(adapt_row(AdaptOption::Lives), OptionRow::Amount);
}

TEST(Adaptive, StepValuesEvenAndSnapped) {
    const Adaptation life{.option = AdaptOption::Lifetime, .easy = 1000, .hard = 400, .steps = 4};
    EXPECT_EQ(values(life), (std::vector<int>{1000, 800, 600, 400}));
    // К шагу опции: размер — чётный.
    const Adaptation size{.option = AdaptOption::Size, .easy = 40, .hard = 20, .steps = 4};
    for (const int v : values(size))
        EXPECT_EQ(v % kTargetSizeStep, 0) << v;
    EXPECT_EQ(values(size).front(), 40);
    EXPECT_EQ(values(size).back(), 20);
    // Слова — по порядку.
    const Adaptation range{.option = AdaptOption::Range,
                           .easy = static_cast<int>(Range::Near),
                           .hard = static_cast<int>(Range::Far),
                           .steps = 3};
    EXPECT_EQ(at_step(MeasureOptions{}, range, 2).range, Range::Mid);
    EXPECT_EQ(at_step(MeasureOptions{}, range, 3).range, Range::Far);
    // Ступень вне — к краю.
    EXPECT_EQ(adapt_value(life, 0), 1000);
    EXPECT_EQ(adapt_value(life, 9), 400);
    // Без правила опции не меняются.
    EXPECT_EQ(at_step(MeasureOptions{}, Adaptation{}, 3), MeasureOptions{});
}

TEST(Adaptive, DefaultRuleGoesToHarder) {
    MeasureOptions m;
    m.lifetime_ms = 1500;
    const Adaptation life = default_adaptation(AdaptOption::Lifetime, m);
    EXPECT_EQ(life.easy, 1500);
    EXPECT_EQ(life.hard, kMinLifetimeMs);
    EXPECT_EQ(life.steps, kDefaultAdaptSteps);
    const Adaptation targets = default_adaptation(AdaptOption::Targets, m);
    EXPECT_EQ(targets.easy, m.targets);
    EXPECT_EQ(targets.hard, kMaxTargets);
    // Опция уже на трудном краю — лёгкая ступень на другом.
    m.target_size = kMinTargetSize;
    const Adaptation size = default_adaptation(AdaptOption::Size, m);
    EXPECT_EQ(size.easy, kMaxTargetSize);
    EXPECT_EQ(size.hard, kMinTargetSize);
    const Adaptation dash = default_adaptation(AdaptOption::Dash, m);
    EXPECT_EQ(dash.easy, static_cast<int>(Dash::None));
    EXPECT_EQ(dash.hard, static_cast<int>(Dash::Knife));
}

TEST(Adaptive, RuleIntoBounds) {
    Adaptation a{.option = AdaptOption::Lifetime, .easy = 1050, .hard = 100, .steps = 30};
    EXPECT_EQ(reset_out_of_range(a), 3);
    EXPECT_EQ(a.easy, 1100);
    EXPECT_EQ(a.hard, kMinLifetimeMs);
    EXPECT_EQ(a.steps, kDefaultAdaptSteps);
    // Ступеней не больше, чем значений между краями.
    Adaptation range{.option = AdaptOption::Range, .easy = 1, .hard = 3, .steps = 6};
    EXPECT_EQ(reset_out_of_range(range), 1);
    EXPECT_EQ(range.steps, 3);
    // Края равны — правило снято.
    Adaptation flat{.option = AdaptOption::Targets, .easy = 2, .hard = 2, .steps = 3};
    EXPECT_GT(reset_out_of_range(flat), 0);
    EXPECT_FALSE(flat.active());
    Adaptation none;
    EXPECT_EQ(reset_out_of_range(none), 0);
    // Этап проверяет и своё правило.
    Stage stage;
    stage.adapt = {.option = AdaptOption::Size, .easy = 41, .hard = 20, .steps = 5};
    EXPECT_EQ(reset_out_of_range(stage), 1);
    EXPECT_EQ(stage.adapt.easy, 42);
}

TEST(Adaptive, StepEndsAndSteps) {
    Adaptation a{.option = AdaptOption::Targets, .easy = 1, .hard = 3, .steps = 3};
    // Край не встаёт на другой — шагает дальше.
    step_adapt_end(a, false, 2);
    EXPECT_EQ(a.easy, 4);
    step_adapt_end(a, true, 10);
    EXPECT_EQ(a.hard, kMaxTargets);
    // Ступеней — не больше значений между краями (4 и 5 — два).
    EXPECT_EQ(a.steps, 2);
    step_adapt_steps(a, 5);
    EXPECT_EQ(a.steps, 2);
    step_adapt_end(a, false, -3);
    EXPECT_EQ(a.easy, 1);
    step_adapt_steps(a, 5);
    EXPECT_EQ(a.steps, 5);
    // Край на границе и другой рядом — некуда.
    Adaptation r{.option = AdaptOption::Range, .easy = 2, .hard = 3, .steps = 2};
    step_adapt_end(r, false, 1);
    EXPECT_EQ(r.easy, 2);
}

TEST(Adaptive, AppliesByVariant) {
    MeasureOptions m;
    EXPECT_TRUE(adapt_applies(AdaptOption::Size, m));
    EXPECT_FALSE(adapt_applies(AdaptOption::Range, m)) << "дальность — только у площадки";
    m.ending = Ending::Time;
    EXPECT_FALSE(adapt_applies(AdaptOption::Lives, m)) << "жизни — только по жизням";
    m.stimulus = Stimulus::Peek;
    m.arena = Arena::Yard;
    EXPECT_TRUE(adapt_applies(AdaptOption::Range, m));
    EXPECT_TRUE(adapt_applies(AdaptOption::Dash, m));
}

TEST(Adaptive, WordsAndRuleKey) {
    EXPECT_EQ(adapt_word(AdaptOption::Range, static_cast<int>(Range::Far)), "far");
    EXPECT_EQ(adapt_word(AdaptOption::Lifetime, 600), "600");
    EXPECT_EQ(parse_adapt_value(AdaptOption::Dash, "knife"), static_cast<int>(Dash::Knife));
    EXPECT_EQ(parse_adapt_value(AdaptOption::Range, "any"), std::nullopt);
    EXPECT_EQ(parse_adapt_value(AdaptOption::Size, "x"), std::nullopt);
    const Adaptation a{.option = AdaptOption::Lifetime, .easy = 1000, .hard = 400, .steps = 4};
    EXPECT_EQ(adapt_rule_key(a), "lifetime_ms:1000:400:4");
    EXPECT_EQ(adapt_rule_key(Adaptation{}), "");
}

TEST(Adaptive, StaircaseTwoUpOneDown) {
    const Adaptation a{.option = AdaptOption::Lifetime, .easy = 1000, .hard = 400, .steps = 4};
    AdaptState s;
    adapt_sync(s, a);
    EXPECT_EQ(s.step, 1);
    EXPECT_EQ(s.rule, adapt_rule_key(a));
    // Один успех — серия, второй — ступень трудней.
    adapt_after(s, a, true);
    EXPECT_EQ(s.step, 1);
    EXPECT_EQ(s.streak, 1);
    EXPECT_EQ(s.best, 1);
    adapt_after(s, a, true);
    EXPECT_EQ(s.step, 2);
    EXPECT_EQ(s.streak, 0);
    // Неудача — легче, серия — с нуля; на первой ступени — она же.
    adapt_after(s, a, true);
    adapt_after(s, a, false);
    EXPECT_EQ(s.step, 1);
    EXPECT_EQ(s.streak, 0);
    EXPECT_EQ(s.best, 2);
    adapt_after(s, a, false);
    EXPECT_EQ(s.step, 1);
    // Выше последней — не поднимается.
    for (int i = 0; i < 20; ++i)
        adapt_after(s, a, true);
    EXPECT_EQ(s.step, 4);
    EXPECT_EQ(s.best, 4);
}

TEST(Adaptive, NewRuleStartsOver) {
    const Adaptation a{.option = AdaptOption::Lifetime, .easy = 1000, .hard = 400, .steps = 4};
    AdaptState s{.step = 3, .streak = 1, .best = 4, .rule = adapt_rule_key(a)};
    adapt_sync(s, a);
    EXPECT_EQ(s, (AdaptState{.step = 3, .streak = 1, .best = 4, .rule = adapt_rule_key(a)}));
    Adaptation shorter = a;
    shorter.steps = 3;
    adapt_sync(s, shorter);
    EXPECT_EQ(s, (AdaptState{.step = 1, .streak = 0, .best = 0, .rule = adapt_rule_key(shorter)}));
    // Чужие значения — в границы.
    AdaptState odd{.step = 40, .streak = 9, .best = -2, .rule = adapt_rule_key(a)};
    adapt_sync(odd, a);
    EXPECT_EQ(odd, (AdaptState{.step = 4, .streak = 1, .best = 0, .rule = adapt_rule_key(a)}));
}

}  // namespace
}  // namespace aim::core
