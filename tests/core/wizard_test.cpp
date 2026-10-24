// Мастер упражнения (D-101): ответы каждого шага у каждого вида, сброс
// по первому шагу, строки шага, этап с условием и «Усложнять», разминка.

#include "core/wizard.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace aim::core {
namespace {

// Ответ шага с подписью label; нет — пусто.
std::optional<int> answer(const Wizard& w, std::string_view label) {
    const std::vector<WizardAnswer> all = w.answers();
    const auto it = std::ranges::find(all, label, &WizardAnswer::label);
    if (it == all.end()) return std::nullopt;
    return static_cast<int>(it - all.begin());
}

// Выбрать ответ label на шаге step.
void pick(Wizard& w, WizardStep step, std::string_view label) {
    w.go(step);
    const std::optional<int> i = answer(w, label);
    ASSERT_TRUE(i.has_value()) << label;
    w.choose(i.value_or(-1));
    EXPECT_EQ(w.chosen(), i) << label;
}

bool has_row(const Wizard& w, const WizardRow& row) {
    const std::vector<WizardRow> rows = w.rows();
    return std::ranges::find(rows, row) != rows.end();
}

TEST(Wizard, StartsWithHitAndWalksSteps) {
    Wizard w;
    EXPECT_EQ(w.step(), WizardStep::Skill);
    EXPECT_EQ(w.skill(), Skill::Hit);
    EXPECT_EQ(w.chosen(), static_cast<int>(Skill::Hit));
    EXPECT_EQ(w.answers().size(), static_cast<std::size_t>(kSkills));
    EXPECT_EQ(w.options(), preset_options(1, {}));
    w.back();
    EXPECT_EQ(w.step(), WizardStep::Skill);
    for (int i = 1; i < kWizardSteps; ++i)
        w.next();
    EXPECT_TRUE(w.last());
    w.next();
    EXPECT_EQ(w.step(), WizardStep::Harder);
    // У каждого шага — вопрос и хоть один ответ, у каждого вида.
    for (int s = 0; s < kSkills; ++s) {
        w.go(WizardStep::Skill);
        w.choose(s);
        for (int step = 0; step < kWizardSteps; ++step) {
            w.go(static_cast<WizardStep>(step));
            EXPECT_FALSE(w.question().empty());
            EXPECT_FALSE(w.answers().empty()) << s << ' ' << step;
            EXPECT_LE(w.answers().size(), static_cast<std::size_t>(kMaxWizardAnswers));
            EXPECT_TRUE(w.chosen().has_value()) << "вид " << s << ", шаг " << step;
        }
    }
}

TEST(Wizard, SkillResetsOtherSteps) {
    Wizard w;
    pick(w, WizardStep::Targets, "Движутся");
    pick(w, WizardStep::Success, "Точность");
    pick(w, WizardStep::Harder, "Меньше цель");
    w.toggle(WarmupRow{});
    EXPECT_TRUE(w.options().moving);
    EXPECT_TRUE(w.warmup());
    // Вид заново — опции встроенного сценария вида, без условия и правила.
    pick(w, WizardStep::Skill, "Слежение");
    EXPECT_EQ(w.skill(), Skill::Tracking);
    EXPECT_EQ(w.options(), preset_options(3, {}));
    EXPECT_EQ(w.stage(), stage_of(preset_options(3, {})));
    EXPECT_FALSE(w.warmup());
    EXPECT_EQ(w.step(), WizardStep::Skill) << "шаг — тот же";
}

TEST(Wizard, SignalAnswers) {
    Wizard w;
    pick(w, WizardStep::Skill, "Реакцию на сигнал");
    EXPECT_EQ(w.options().stimulus, Stimulus::Screen);
    pick(w, WizardStep::Targets, "Иногда не приходит");
    EXPECT_TRUE(w.options().catch_trials);
    EXPECT_TRUE(has_row(w, OptionRow::Cue));
    pick(w, WizardStep::Action, "Две кнопки по цвету");
    EXPECT_EQ(w.options().choice, Buttons::Two);
    // Тон: пустых проб, подсказки и выбора кнопки у него нет.
    pick(w, WizardStep::Setting, "Звучит тон");
    EXPECT_EQ(w.options().stimulus, Stimulus::Sound);
    EXPECT_FALSE(w.options().catch_trials);
    EXPECT_EQ(w.options().choice, Buttons::Left);
    w.go(WizardStep::Targets);
    EXPECT_EQ(w.answers().size(), 1U);
    EXPECT_TRUE(w.rows().empty());
    // Цели нет — усложнять можно только жизни, если по жизням.
    w.go(WizardStep::Harder);
    EXPECT_EQ(answer(w, "Меньше цель"), std::nullopt);
}

TEST(Wizard, FlatAnswersAndRows) {
    Wizard w;
    pick(w, WizardStep::Setting, "Несколько сразу");
    EXPECT_EQ(w.options().targets, 3);
    EXPECT_TRUE(has_row(w, OptionRow::Targets));
    w.step_row(OptionRow::Targets, 2);
    EXPECT_EQ(w.options().targets, 5);
    EXPECT_EQ(w.chosen(), answer(w, "Несколько сразу"));
    pick(w, WizardStep::Setting, "Одна цель");
    EXPECT_EQ(w.options().targets, 1);
    EXPECT_FALSE(has_row(w, OptionRow::Targets));

    w.go(WizardStep::Targets);
    for (const OptionRow r :
         {OptionRow::Appear, OptionRow::Bombs, OptionRow::Size, OptionRow::Lifetime})
        EXPECT_TRUE(has_row(w, r)) << static_cast<int>(r);
    w.step_row(OptionRow::Size, -5);
    EXPECT_EQ(w.options().target_size, 30);
    EXPECT_EQ(w.value(OptionRow::Size), option_value(w.options(), OptionRow::Size));

    pick(w, WizardStep::Action, "Четыре кнопки по цвету");
    EXPECT_EQ(w.options().buttons, Buttons::Four);
    // Наведение: кнопок и бомб нет, бомбы — не строка.
    pick(w, WizardStep::Action, "Держать прицел");
    EXPECT_EQ(w.options().action, Action::Hover);
    EXPECT_EQ(w.options().buttons, Buttons::Left);
    w.go(WizardStep::Targets);
    EXPECT_FALSE(has_row(w, OptionRow::Bombs));
}

TEST(Wizard, PeekAnswersAndRows) {
    Wizard w;
    pick(w, WizardStep::Skill, "Выглядывание в 3D");
    EXPECT_EQ(w.options().stimulus, Stimulus::Peek);
    w.go(WizardStep::Setting);
    EXPECT_TRUE(has_row(w, OptionRow::Targets)) << "противников сразу — строкой всегда";
    pick(w, WizardStep::Targets, "Ходит на виду");
    EXPECT_TRUE(w.options().moving);
    EXPECT_TRUE(has_row(w, OptionRow::Lifetime));
    EXPECT_TRUE(has_row(w, OptionRow::Cue));
    EXPECT_FALSE(has_row(w, OptionRow::Range));
    // Площадка: ответы — перебежка, дальность и «ходит» — строками.
    pick(w, WizardStep::Setting, "Площадка с ящиками");
    pick(w, WizardStep::Targets, "Бежит с ножом");
    EXPECT_EQ(w.options().dash, Dash::Knife);
    EXPECT_TRUE(has_row(w, OptionRow::Range));
    EXPECT_FALSE(has_row(w, OptionRow::Lifetime)) << "у перебежки бег сам задаёт время";
    pick(w, WizardStep::Targets, "Выходит из-за ящика");
    EXPECT_TRUE(has_row(w, OptionRow::Moving));
    // Другая сцена — перебежки и дальности нет (normalized).
    pick(w, WizardStep::Setting, "Два прохода");
    EXPECT_EQ(w.options().arena, Arena::Doors);
    EXPECT_EQ(w.options().dash, Dash::None);
    pick(w, WizardStep::Action, "Стою на месте");
    EXPECT_FALSE(w.options().walking);
    EXPECT_TRUE(has_row(w, OptionRow::Prefire));
    w.toggle(OptionRow::Prefire);
    EXPECT_TRUE(w.options().prefire);
    EXPECT_EQ(w.value(OptionRow::Prefire), option_value(w.options(), OptionRow::Prefire));
}

TEST(Wizard, SuccessIsStageCondition) {
    Wizard w;
    w.go(WizardStep::Success);
    EXPECT_EQ(w.chosen(), answer(w, "Просто пройти"));
    EXPECT_FALSE(has_row(w, StageRow::Attempts));
    EXPECT_TRUE(has_row(w, OptionRow::Ending));
    EXPECT_TRUE(has_row(w, OptionRow::Amount));
    pick(w, WizardStep::Success, "Точность и реакция");
    EXPECT_EQ(w.stage().pass_accuracy, kAdaptAccuracy);
    EXPECT_EQ(w.stage().pass_reaction_ms, kAdaptReactionMs);
    EXPECT_TRUE(has_row(w, StageRow::Accuracy));
    EXPECT_TRUE(has_row(w, StageRow::Reaction));
    EXPECT_TRUE(has_row(w, StageRow::Attempts));
    // Заданное значение остаётся, пока условие есть.
    w.step_row(StageRow::Accuracy, 2);
    EXPECT_EQ(w.stage().pass_accuracy, 90);
    pick(w, WizardStep::Success, "Точность");
    EXPECT_EQ(w.stage().pass_accuracy, 90);
    EXPECT_EQ(w.stage().pass_reaction_ms, 0);
    EXPECT_EQ(w.value(StageRow::Accuracy), stage_value(w.stage(), w.options(), StageRow::Accuracy));
    w.step_row(StageRow::Attempts, 2);
    EXPECT_EQ(w.stage().attempts, kDefaultAttempts + 2);
    pick(w, WizardStep::Success, "Просто пройти");
    EXPECT_EQ(w.stage().attempts, kDefaultAttempts) << "попытки без условия — по умолчанию";
    // У наведения точности нет — и ответов с ней.
    pick(w, WizardStep::Skill, "Слежение");
    w.go(WizardStep::Success);
    EXPECT_EQ(answer(w, "Точность"), std::nullopt);
    EXPECT_EQ(w.answers().size(), 2U);
}

TEST(Wizard, HarderSetsRuleWithDefaultCondition) {
    Wizard w;
    w.go(WizardStep::Harder);
    EXPECT_EQ(w.chosen(), answer(w, "Не усложнять"));
    EXPECT_EQ(answer(w, "Дальше противник"), std::nullopt);
    ASSERT_TRUE(answer(w, "Меньше жизней").has_value()) << "по жизням — есть";
    pick(w, WizardStep::Harder, "Короче жизнь цели");
    EXPECT_EQ(w.stage().adapt, default_adaptation(AdaptOption::Lifetime, w.options()));
    EXPECT_EQ(w.stage().pass_accuracy, kAdaptAccuracy) << "без условия — условие по умолчанию";
    EXPECT_TRUE(has_row(w, StageRow::AdaptHard));
    EXPECT_TRUE(has_row(w, StageRow::AdaptSteps));
    w.step_row(StageRow::AdaptSteps, -2);
    EXPECT_EQ(w.stage().adapt.steps, kDefaultAdaptSteps - 2);
    // Предпросмотр на этом шаге — трудная ступень.
    EXPECT_EQ(w.preview().lifetime_ms, kMinLifetimeMs);
    w.go(WizardStep::Targets);
    EXPECT_EQ(w.preview(), w.options());
    // Опция правила к замеру больше не относится — правила нет.
    pick(w, WizardStep::Harder, "Меньше жизней");
    pick(w, WizardStep::Success, "Точность");
    w.toggle(OptionRow::Ending);
    EXPECT_EQ(w.options().ending, Ending::Time);
    EXPECT_FALSE(w.stage().adapt.active());
    // Условие уже есть — его не трогает.
    w.step_row(StageRow::Accuracy, -2);
    pick(w, WizardStep::Harder, "Меньше цель");
    EXPECT_EQ(w.stage().pass_accuracy, kAdaptAccuracy - 10);
    // У 3D-площадки — дальность и перебежка.
    pick(w, WizardStep::Skill, "Выглядывание в 3D");
    pick(w, WizardStep::Setting, "Площадка с ящиками");
    pick(w, WizardStep::Harder, "Дальше противник");
    EXPECT_EQ(w.stage().adapt.option, AdaptOption::Range);
}

TEST(Wizard, StagesAndWarmup) {
    Wizard w;
    pick(w, WizardStep::Success, "Точность");
    EXPECT_EQ(w.stages(), std::vector<Stage>{w.stage()});
    w.go(WizardStep::Harder);
    EXPECT_TRUE(has_row(w, WarmupRow{}));
    EXPECT_TRUE(Wizard::toggles(WarmupRow{}));
    EXPECT_FALSE(Wizard::toggles(StageRow::AdaptSteps));
    EXPECT_FALSE(Wizard::toggles(OptionRow::Size));
    w.toggle(WarmupRow{});
    const std::vector<Stage> stages = w.stages();
    ASSERT_EQ(stages.size(), 2U);
    const Stage& warm = stages.front();
    EXPECT_FALSE(has_condition(warm));
    EXPECT_FALSE(warm.adapt.active());
    const MeasureOptions& o = warm.variants.front();
    EXPECT_EQ(o.ending, Ending::Time);
    EXPECT_EQ(o.duration_s, kWarmupS);
    EXPECT_EQ(o.lifetime_ms, 1500);
    EXPECT_EQ(o.target_size, 50);
    EXPECT_EQ(w.stages().back(), w.stage());
    EXPECT_EQ(w.value(WarmupRow{}), "да");
    // В границах опций.
    MeasureOptions big;
    big.target_size = kMaxTargetSize;
    big.lifetime_ms = kMaxLifetimeMs;
    big.speedup = true;
    const MeasureOptions b = warmup_stage(big).variants.front();
    EXPECT_EQ(b.target_size, kMaxTargetSize);
    EXPECT_EQ(b.lifetime_ms, kMaxLifetimeMs);
    EXPECT_FALSE(b.speedup);
    EXPECT_EQ(b.target_size % kTargetSizeStep, 0);
}

TEST(Wizard, NameBySkill) {
    Wizard w;
    EXPECT_EQ(w.name(), "Попадание");
    pick(w, WizardStep::Skill, "Выглядывание в 3D");
    EXPECT_EQ(w.name(), "Выглядывание");
    EXPECT_EQ(wizard_step_name(WizardStep::Harder), "Сложность");
}

}  // namespace
}  // namespace aim::core
