#include "core/wizard.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <utility>

#include "core/lang.h"

namespace aim::core {

namespace {

// Вид: сигнал без цели, цели на поле или 3D — от него вопросы и ответы.
enum class Family : std::uint8_t { Signal, Flat, Peek };

Family family_of(const MeasureOptions& o) {
    if (is_signal(o.stimulus)) return Family::Signal;
    return o.stimulus == Stimulus::Peek ? Family::Peek : Family::Flat;
}

// Ответ: подпись, пояснение, что он меняет в этапе и равен ли ему этап.
struct Choice {
    WizardAnswer answer;
    std::function<void(Stage&)> apply;
    std::function<bool(const Stage&)> match;
};

MeasureOptions& opts(Stage& s) {
    return s.variants.front();
}
const MeasureOptions& opts(const Stage& s) {
    return s.variants.front();
}

// Ответ, который ставит поле field опций в value.
template <class T>
Choice set(WizardAnswer answer, T MeasureOptions::*field, T value) {
    return {answer, [=](Stage& s) { opts(s).*field = value; },
            [=](const Stage& s) { return opts(s).*field == value; }};
}

// Ответ, который сам ничего не меняет: у вида выбирать нечего.
Choice only(WizardAnswer answer) {
    return {answer, [](Stage&) {}, [](const Stage&) { return true; }};
}

// Первый шаг: вид, его встроенный сценарий и имя сценария мастера.
struct SkillInfo {
    WizardAnswer answer;
    int preset = 0;
    std::string_view name;
};
constexpr std::array<SkillInfo, kSkills> kSkillInfo{{
    {{"Реакцию на сигнал",
      "Окно меняет цвет или звучит тон через случайную паузу — ответь как можно быстрее."},
     0,
     "Реакция на сигнал"},
    {{"Попадание", "Круги появляются по полю — щёлкай точно и быстро."}, 1, "Попадание"},
    {{"Флик", "Круг сразу полного размера и живёт недолго — резкий перенос прицела."}, 4, "Флик"},
    {{"Слежение", "Держи курсор на движущемся круге, пока он не засчитается."}, 3, "Слежение"},
    {{"Выбор кнопки", "Цвет цели задаёт кнопку мыши: синие — ЛКМ, красные — ПКМ."},
     2,
     "Выбор кнопки"},
    {{"Выглядывание в 3D", "3D: противник выходит из-за укрытия — наведись и выстрели."},
     5,
     "Выглядывание"},
}};

// Подпись и пояснение ответа «Усложнять» опцией o.
WizardAnswer harder_answer(AdaptOption o, bool peek) {
    switch (o) {
        case AdaptOption::Size:
            return {"Меньше цель", "Цель меньше с каждой ступенью — до самой маленькой."};
        case AdaptOption::Lifetime:
            return peek ? WizardAnswer{"Короче на виду",
                                       "Противник на виду меньше с каждой ступенью."}
                        : WizardAnswer{"Короче жизнь цели", "Цель живёт меньше с каждой ступенью."};
        case AdaptOption::Targets:
            return peek ? WizardAnswer{"Больше противников",
                                       "Противников сразу больше с каждой ступенью."}
                        : WizardAnswer{"Больше целей", "Целей сразу больше с каждой ступенью."};
        case AdaptOption::Lives: return {"Меньше жизней", "Ошибок можно меньше с каждой ступенью."};
        case AdaptOption::Range:
            return {"Дальше противник", "Противник дальше с каждой ступенью: близко → далеко."};
        case AdaptOption::Dash:
            return {"Быстрее перебежка", "Противник перебегает быстрее с каждой ступенью."};
    }
    return {};
}

// Ответы шага step у этапа s (первый шаг — отдельно, Wizard::answers).
std::vector<Choice> choices(WizardStep step, const Stage& s) {
    const MeasureOptions& o = opts(s);
    const Family family = family_of(o);
    std::vector<Choice> out;
    switch (step) {
        case WizardStep::Skill: break;
        case WizardStep::Setting:
            if (family == Family::Signal) {
                out.push_back(set({"Окно меняет цвет", "Сигнал — смена цвета всего окна."},
                                  &MeasureOptions::stimulus, Stimulus::Screen));
                out.push_back(
                    set({"Звучит тон", "Сигнал — тон в наушниках или колонках; окно не меняется."},
                        &MeasureOptions::stimulus, Stimulus::Sound));
            } else if (family == Family::Flat) {
                out.push_back(
                    set({"Одна цель", "На поле — одна цель за раз."}, &MeasureOptions::targets, 1));
                out.push_back({{"Несколько сразу", "На поле сразу несколько целей — бери любую."},
                               [](Stage& st) { opts(st).targets = std::max(opts(st).targets, 3); },
                               [](const Stage& st) { return opts(st).targets > 1; }});
            } else {
                out.push_back(set({"Проход в стене", "Противник выглядывает из-за угла прохода."},
                                  &MeasureOptions::arena, Arena::Doorway));
                out.push_back(
                    set({"Площадка с ящиками", "Противник выходит из-за ящиков на 5–50 м."},
                        &MeasureOptions::arena, Arena::Yard));
                out.push_back(set({"Два прохода", "Стена с двумя проходами — выход из любого."},
                                  &MeasureOptions::arena, Arena::Doors));
            }
            break;
        case WizardStep::Targets:
            if (o.stimulus == Stimulus::Screen) {
                out.push_back(set({"Приходит всегда", "Сигнал — после каждой паузы."},
                                  &MeasureOptions::catch_trials, false));
                out.push_back(
                    set({"Иногда не приходит",
                         "Пустые пробы: в каждой десятой сигнала нет — щелчок в ней — ошибка."},
                        &MeasureOptions::catch_trials, true));
            } else if (o.stimulus == Stimulus::Sound) {
                out.push_back(only({"Тон после паузы", "Тон звучит после случайной паузы."}));
            } else if (family == Family::Flat) {
                out.push_back(set({"Стоят", "Цель появляется и исчезает на месте."},
                                  &MeasureOptions::moving, false));
                out.push_back(set({"Движутся", "Цель движется и отскакивает от краёв поля."},
                                  &MeasureOptions::moving, true));
            } else if (o.arena == Arena::Yard) {
                out.push_back(set({"Выходит из-за ящика", "Выходит, стоит на виду и прячется."},
                                  &MeasureOptions::dash, Dash::None));
                out.push_back(set({"Перебегает шагом", "Идёт от ящика к ящику, не стоит."},
                                  &MeasureOptions::dash, Dash::Walk));
                out.push_back(set({"Перебегает бегом", "Бежит от ящика к ящику."},
                                  &MeasureOptions::dash, Dash::Run));
                out.push_back(set({"Бежит с ножом", "Бежит быстрее всех — с ножом."},
                                  &MeasureOptions::dash, Dash::Knife));
            } else {
                out.push_back(set({"Стоит на виду", "Выглядывает, стоит и прячется."},
                                  &MeasureOptions::moving, false));
                out.push_back(set({"Ходит на виду", "Выходит и ходит вдоль стены."},
                                  &MeasureOptions::moving, true));
            }
            break;
        case WizardStep::Action:
            if (o.stimulus == Stimulus::Screen) {
                out.push_back(set({"Любая кнопка", "Ответ — любой кнопкой мыши."},
                                  &MeasureOptions::choice, Buttons::Left));
                out.push_back(set({"Две кнопки по цвету", "Синий — ЛКМ, красный — ПКМ."},
                                  &MeasureOptions::choice, Buttons::Two));
                out.push_back(
                    set({"Четыре кнопки по цвету", "Ещё зелёный — кнопка 4, жёлтый — кнопка 5."},
                        &MeasureOptions::choice, Buttons::Four));
            } else if (o.stimulus == Stimulus::Sound) {
                out.push_back(only({"Любая кнопка", "Ответ — любой кнопкой мыши."}));
            } else if (family == Family::Flat) {
                const auto click = [](Buttons b) {
                    return [b](Stage& st) {
                        opts(st).action = Action::Click;
                        opts(st).buttons = b;
                    };
                };
                const auto clicks = [](Buttons b) {
                    return [b](const Stage& st) {
                        return opts(st).action == Action::Click && opts(st).buttons == b;
                    };
                };
                out.push_back({{"Щелчок ЛКМ", "Каждая цель — левой кнопкой."},
                               click(Buttons::Left),
                               clicks(Buttons::Left)});
                out.push_back({{"Две кнопки по цвету", "Синие — ЛКМ, красные — ПКМ."},
                               click(Buttons::Two),
                               clicks(Buttons::Two)});
                out.push_back(
                    {{"Четыре кнопки по цвету", "Ещё зелёные — кнопка 4, жёлтые — кнопка 5."},
                     click(Buttons::Four),
                     clicks(Buttons::Four)});
                out.push_back(set({"Держать прицел", "Цель засчитывается, пока курсор на ней."},
                                  &MeasureOptions::action, Action::Hover));
            } else {
                out.push_back(set({"Стою на месте", "Только взгляд мышью и выстрел."},
                                  &MeasureOptions::walking, false));
                out.push_back(set({"Хожу WASD", "Можно шагать, приседать и прыгать."},
                                  &MeasureOptions::walking, true));
            }
            break;
        case WizardStep::Success: {
            // Условие этапа (D-97): какое задано; значения — по умолчанию
            // «Усложнять» (D-100), заданные — как есть.
            const auto when = [](bool accuracy, bool reaction) {
                return Choice{
                    {},
                    [=](Stage& st) {
                        st.pass_accuracy =
                            !accuracy ? 0
                                      : (st.pass_accuracy > 0 ? st.pass_accuracy : kAdaptAccuracy);
                        st.pass_reaction_ms = !reaction
                                                  ? 0
                                                  : (st.pass_reaction_ms > 0 ? st.pass_reaction_ms
                                                                             : kAdaptReactionMs);
                    },
                    [=](const Stage& st) {
                        return (st.pass_accuracy > 0) == accuracy &&
                               (st.pass_reaction_ms > 0) == reaction;
                    }};
            };
            const bool accuracy = accuracy_applies(o);
            out.push_back(when(false, false));
            out.back().answer = {"Просто пройти",
                                 "Без условия — этап засчитан после любого итога."};
            if (accuracy) {
                out.push_back(when(true, false));
                out.back().answer = {"Точность",
                                     "Точность не ниже заданной — иначе этап ещё раз, пока есть "
                                     "попытки."};
            }
            out.push_back(when(false, true));
            out.back().answer = {"Реакция", "Медиана чистой реакции не выше заданной."};
            if (accuracy) {
                out.push_back(when(true, true));
                out.back().answer = {"Точность и реакция", "Оба условия сразу."};
            }
            break;
        }
        case WizardStep::Harder: {
            out.push_back({{"Не усложнять", "Этап всегда одинаковый."},
                           [](Stage& st) { st.adapt = {}; },
                           [](const Stage& st) { return !st.adapt.active(); }});
            for (int i = 0; i < kAdaptOptions; ++i) {
                const auto a = static_cast<AdaptOption>(i);
                if (!adapt_applies(a, o)) continue;
                out.push_back({harder_answer(a, family == Family::Peek),
                               [a](Stage& st) { set_adaptation(st, a, opts(st)); },
                               [a](const Stage& st) { return st.adapt.option == a; }});
            }
            break;
        }
    }
    return out;
}

// Значение опции v ×factor — к шагу step и в границах.
int scaled(int v, double factor, int step, int min, int max) {
    const double raw = std::round(v * factor / step) * step;
    return std::clamp(static_cast<int>(raw), min, max);
}

}  // namespace

Stage warmup_stage(const MeasureOptions& options) {
    MeasureOptions o = options;
    o.ending = Ending::Time;
    o.duration_s = kWarmupS;
    o.speedup = false;
    o.lifetime_ms =
        scaled(o.lifetime_ms, kWarmupLifetime, kLifetimeStepMs, kMinLifetimeMs, kMaxLifetimeMs);
    o.target_size =
        scaled(o.target_size, kWarmupSize, kTargetSizeStep, kMinTargetSize, kMaxTargetSize);
    return stage_of(normalized(o));
}

std::string_view wizard_step_name(WizardStep step) {
    switch (step) {
        case WizardStep::Skill: return tr("Навык");
        case WizardStep::Setting: return tr("Где");
        case WizardStep::Targets: return tr("Цели");
        case WizardStep::Action: return tr("Действие");
        case WizardStep::Success: return tr("Успех");
        case WizardStep::Harder: return tr("Сложность");
    }
    return {};
}

Wizard::Wizard() {
    choose(static_cast<int>(Skill::Hit));
}

void Wizard::next() {
    if (!last()) step_ = static_cast<WizardStep>(static_cast<int>(step_) + 1);
}

void Wizard::back() {
    if (step_ != WizardStep::Skill) step_ = static_cast<WizardStep>(static_cast<int>(step_) - 1);
}

std::string_view Wizard::question() const {
    const Family family = family_of(options());
    switch (step_) {
        case WizardStep::Skill: return tr("Что отработать?");
        case WizardStep::Setting:
            return tr(family == Family::Signal ? "Какой сигнал?"
                      : family == Family::Flat ? "Сколько целей на поле?"
                                               : "Где противник?");
        case WizardStep::Targets:
            return tr(family == Family::Signal ? "Всегда ли приходит сигнал?"
                      : family == Family::Flat ? "Что делают цели?"
                                               : "Что делает противник?");
        case WizardStep::Action: return tr("Что делаешь ты?");
        case WizardStep::Success: return tr("Что считать успехом?");
        case WizardStep::Harder: return tr("Как усложнять?");
    }
    return {};
}

std::vector<WizardAnswer> Wizard::answers() const {
    std::vector<WizardAnswer> out;
    if (step_ == WizardStep::Skill) {
        for (const SkillInfo& s : kSkillInfo)
            out.push_back({tr(s.answer.label), tr(s.answer.hint)});
        return out;
    }
    for (const Choice& c : choices(step_, stage_))
        out.push_back({tr(c.answer.label), tr(c.answer.hint)});
    return out;
}

std::optional<int> Wizard::chosen() const {
    if (step_ == WizardStep::Skill) return static_cast<int>(skill_);
    const std::vector<Choice> all = choices(step_, stage_);
    for (int i = 0; i < static_cast<int>(all.size()); ++i)
        if (all.at(static_cast<std::size_t>(i)).match(stage_)) return i;
    return std::nullopt;
}

void Wizard::choose(int i) {
    if (step_ == WizardStep::Skill) {
        if (i < 0 || i >= kSkills) return;
        skill_ = static_cast<Skill>(i);
        stage_ = stage_of(
            preset_options(kSkillInfo.at(static_cast<std::size_t>(i)).preset, PresetSettings{}));
        warmup_ = false;
        return;
    }
    const std::vector<Choice> all = choices(step_, stage_);
    if (i < 0 || i >= static_cast<int>(all.size())) return;
    all.at(static_cast<std::size_t>(i)).apply(stage_);
    fit();
}

std::vector<WizardRow> Wizard::rows() const {
    const MeasureOptions& o = options();
    std::vector<WizardRow> out;
    const auto add = [&](OptionRow r) {
        if (option_applies(o, r)) out.emplace_back(r);
    };
    switch (step_) {
        case WizardStep::Skill: break;
        case WizardStep::Setting:
            if (family_of(o) == Family::Peek || o.targets > 1) add(OptionRow::Targets);
            break;
        case WizardStep::Targets:
            add(OptionRow::Range);
            // На площадке «ходит на виду» — строкой: ответы там — перебежка.
            if (family_of(o) == Family::Peek && o.arena == Arena::Yard) add(OptionRow::Moving);
            add(OptionRow::Appear);
            add(OptionRow::Bombs);
            add(OptionRow::Size);
            add(OptionRow::Lifetime);
            add(OptionRow::Cue);
            break;
        case WizardStep::Action: add(OptionRow::Prefire); break;
        case WizardStep::Success:
            if (stage_.pass_accuracy > 0 && accuracy_applies(o))
                out.emplace_back(StageRow::Accuracy);
            if (stage_.pass_reaction_ms > 0) out.emplace_back(StageRow::Reaction);
            if (has_condition(stage_)) out.emplace_back(StageRow::Attempts);
            add(OptionRow::Ending);
            add(OptionRow::Amount);
            break;
        case WizardStep::Harder:
            if (stage_.adapt.active()) {
                out.emplace_back(StageRow::AdaptHard);
                out.emplace_back(StageRow::AdaptSteps);
            }
            out.emplace_back(WarmupRow{});
            break;
    }
    return out;
}

std::string Wizard::label(const WizardRow& row) const {
    if (const auto* r = std::get_if<OptionRow>(&row))
        return std::string(option_label(options(), *r));
    if (const auto* r = std::get_if<StageRow>(&row)) return std::string(stage_label(*r));
    return std::string(tr("Разминка перед этапом"));
}

std::string Wizard::value(const WizardRow& row) const {
    if (const auto* r = std::get_if<OptionRow>(&row)) return option_value(options(), *r);
    if (const auto* r = std::get_if<StageRow>(&row)) return stage_value(stage_, options(), *r);
    return std::string(tr(warmup_ ? "да" : "нет"));
}

bool Wizard::toggles(const WizardRow& row) {
    if (const auto* r = std::get_if<OptionRow>(&row)) return option_toggles(*r);
    return std::holds_alternative<WarmupRow>(row);
}

void Wizard::toggle(const WizardRow& row) {
    if (const auto* r = std::get_if<OptionRow>(&row)) {
        if (option_toggles(*r)) toggle_option(opts(), *r);
    } else if (std::holds_alternative<WarmupRow>(row)) {
        warmup_ = !warmup_;
    }
    fit();
}

void Wizard::step_row(const WizardRow& row, int delta) {
    if (const auto* r = std::get_if<OptionRow>(&row)) {
        if (!option_toggles(*r)) step_option(opts(), *r, delta);
    } else if (const auto* s = std::get_if<StageRow>(&row)) {
        step_stage(stage_, *s, delta);
    }
    fit();
}

void Wizard::fit() {
    opts() = normalized(opts());
    if (stage_.adapt.option && !adapt_applies(*stage_.adapt.option, options())) stage_.adapt = {};
    if (!accuracy_applies(options())) stage_.pass_accuracy = 0;
    if (!has_condition(stage_)) stage_.attempts = kDefaultAttempts;
}

MeasureOptions Wizard::preview() const {
    if (step_ == WizardStep::Harder && stage_.adapt.active())
        return at_step(options(), stage_.adapt, stage_.adapt.steps);
    return options();
}

std::vector<Stage> Wizard::stages() const {
    std::vector<Stage> out;
    if (warmup_) out.push_back(warmup_stage(options()));
    out.push_back(stage_);
    return out;
}

std::string_view Wizard::name() const {
    return tr(kSkillInfo.at(static_cast<std::size_t>(skill_)).name);
}

}  // namespace aim::core
