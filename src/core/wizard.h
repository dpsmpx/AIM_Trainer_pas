#pragma once

// Мастер упражнения (D-101): шесть шагов вопросов вместо пустого редактора
// — что отработать, обстановка, что делают цели, что делает игрок, успех,
// усложнение. Ответ — плитка: меняет опции этапа; строки шага — те же, что
// в конструкторе (D-37) и виде «Переход» (D-97, D-100), с теми же шагами.
// Итог — этапы сценария: этап и по желанию разминка перед ним. Без окна.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/measure.h"
#include "core/scenarios.h"

namespace aim::core {

enum class WizardStep : std::uint8_t { Skill, Setting, Targets, Action, Success, Harder };
inline constexpr int kWizardSteps = 6;

/// Что отработать — вид упражнения; опции — от встроенного сценария вида.
enum class Skill : std::uint8_t { Signal, Hit, Flick, Tracking, Choice, Peek };
inline constexpr int kSkills = 6;

/// Ответов на шаге — не больше: плитки в два столбца.
inline constexpr int kMaxWizardAnswers = 6;

/// Разминка (D-101): этап того же вида без условия — по времени, жизнь
/// цели дольше, цель крупнее (в границах опций).
inline constexpr int kWarmupS = 30;
inline constexpr double kWarmupLifetime = 1.5;
inline constexpr double kWarmupSize = 1.25;

/// Строка «Разминка» шага «Усложнение»: переключатель.
struct WarmupRow {
    friend bool operator==(WarmupRow, WarmupRow) = default;
};
/// Строка шага: опция конструктора, строка вида «Переход» или разминка.
using WizardRow = std::variant<OptionRow, StageRow, WarmupRow>;

/// Ответ шага: подпись плитки и пояснение под плитками.
struct WizardAnswer {
    std::string_view label;
    std::string_view hint;
};

/// Этап с разминкой перед ним: опции — те же, по времени kWarmupS, жизнь
/// цели ×kWarmupLifetime, размер ×kWarmupSize; без условия и ступеней.
Stage warmup_stage(const MeasureOptions& options);

class Wizard {
public:
    /// Мастер с первого шага: вид — «Попадание».
    Wizard();

    [[nodiscard]] WizardStep step() const { return step_; }
    /// Перейти к шагу: все шаги доступны сразу — у каждого есть значения.
    void go(WizardStep step) { step_ = step; }
    void next();
    void back();
    [[nodiscard]] bool last() const { return step_ == WizardStep::Harder; }

    /// Вопрос шага — у вида свой (у сигнала цели нет).
    [[nodiscard]] std::string_view question() const;
    /// Ответы шага и выбранный — тот, чьим опциям равен этап; не равен ни
    /// одному (строкой выставлено другое) — пусто.
    [[nodiscard]] std::vector<WizardAnswer> answers() const;
    [[nodiscard]] std::optional<int> chosen() const;
    /// Ответ i: первый шаг — вид заново, остальные шаги — по значениям
    /// вида; иначе — его опции поверх этапа.
    void choose(int i);

    /// Строки шага, что относятся к замеру; у условия — пока оно задано.
    [[nodiscard]] std::vector<WizardRow> rows() const;
    /// Подпись и значение строки для игрока; переключатель или «−»/«+».
    [[nodiscard]] std::string label(const WizardRow& row) const;
    [[nodiscard]] std::string value(const WizardRow& row) const;
    [[nodiscard]] static bool toggles(const WizardRow& row);
    /// Щелчок по строке-переключателю или шаг «−»/«+» на delta.
    void toggle(const WizardRow& row);
    void step_row(const WizardRow& row, int delta);

    [[nodiscard]] Skill skill() const { return skill_; }
    /// Опции этапа и сам этап (условие, попытки, «Усложнять»).
    [[nodiscard]] const MeasureOptions& options() const { return stage_.variants.front(); }
    [[nodiscard]] const Stage& stage() const { return stage_; }
    [[nodiscard]] bool warmup() const { return warmup_; }
    /// Что показывает живой предпросмотр: опции этапа; на шаге «Усложнение»
    /// с правилом — трудная ступень.
    [[nodiscard]] MeasureOptions preview() const;
    /// Этапы сценария: разминка, если отмечена, и этап.
    [[nodiscard]] std::vector<Stage> stages() const;
    /// Имя сценария по виду — на языке интерфейса; без повторов — у меню.
    [[nodiscard]] std::string_view name() const;

private:
    MeasureOptions& opts() { return stage_.variants.front(); }
    /// Правило и условие — к опциям: опция правила к замеру не относится —
    /// правила нет; точность — у наведения нет.
    void fit();

    WizardStep step_ = WizardStep::Skill;
    Skill skill_ = Skill::Hit;
    Stage stage_;
    bool warmup_ = false;
};

/// Шаг мастера по-русски для вкладок: «Навык», «Где», …
std::string_view wizard_step_name(WizardStep step);

}  // namespace aim::core
