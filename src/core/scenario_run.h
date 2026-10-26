#pragma once

// Ход сценария (D-97): этапы по порядку, вариант этапа — случайно при
// каждом начале, условие перехода — по итогу замера этапа, не выполнено —
// повтор, пока есть попытки. Простой сценарий (один этап, один вариант,
// без условия) — один замер, как прежде: генератор вариантов не трогается,
// и начала замеров те же. Этап с правилом «Усложнять» (D-100) играется на
// ступени игрока; итог замера сдвигает её «лесенкой». Замеры и экраны —
// Flow (core/flow.h).

#include <cstdint>
#include <optional>
#include <vector>

#include "core/measure.h"
#include "core/random.h"
#include "core/runs.h"
#include "core/scenarios.h"

namespace aim::core {

/// Итог этапа по его условию.
struct StageResult {
    bool accuracy_failed = false;  ///< точность ниже условия
    bool reaction_failed = false;  ///< медиана чистой реакции выше условия или реакций нет
    bool hold_failed = false;  ///< удержание у стрейфа ниже условия (D-106)
    [[nodiscard]] bool passed() const {
        return !accuracy_failed && !reaction_failed && !hold_failed;
    }

    friend bool operator==(const StageResult&, const StageResult&) = default;
};

/// Условие этапа stage на замере summary — то, что относится к варианту
/// замера: точность (accuracy_applies), медиана чистой реакции по
/// попаданиям (reaction_applies), удержание у стрейфа (hold_applies,
/// D-106).
StageResult check_stage(const Stage& stage, const GameSummary& summary);

/// Успех замера для ступени «Усложнять» (D-100): условие этапа; к
/// варианту замера ни одно не относится — точность не ниже
/// kAdaptAccuracy, где она есть, у стрейфа — удержание не ниже kAdaptHold
/// (D-106), иначе медиана чистой реакции не выше kAdaptReactionMs.
bool adapt_success(const Stage& stage, const GameSummary& summary);

/// Замер хода: этап (с 0), попытка (с 1), замер и итог по условию;
/// ступень «Усложнять», на которой играли, и куда она сдвинулась (0 — у
/// этапа нет правила).
struct StageRun {
    int stage = 0;
    int attempt = 1;
    RunRecord run;
    StageResult result;
    int step = 0;
    int step_after = 0;
};

class ScenarioRun {
public:
    /// Что после итога этапа.
    enum class Next : std::uint8_t {
        Stage,   ///< следующий этап
        Repeat,  ///< тот же этап, следующая попытка
        Done,  ///< сценарий окончен: пройден или попытки кончились
    };

    /// План stages — хотя бы один этап с вариантом (иначе — этап по
    /// умолчанию); adapt — ступени игрока по этапам (нет — с первой).
    explicit ScenarioRun(std::vector<Stage> stages, std::vector<AdaptState> adapt = {});

    /// Составной: этапы, варианты или условие (composite) — ход этапов и
    /// итог сценария; иначе — замер, как прежде.
    [[nodiscard]] bool composite() const { return composite_; }
    /// С первого этапа, первая попытка; вариант — из rng (у одного
    /// варианта rng не трогается). Прежние замеры хода — забыты.
    void restart(Random& rng);
    /// Опции замера этапа сейчас — выбранный вариант, к сути.
    [[nodiscard]] const MeasureOptions& options() const { return options_; }
    /// Этап сейчас (с 0) и их число; попытка этапа (с 1) и сколько их у
    /// него — у этапа без условия одна.
    [[nodiscard]] int stage() const { return stage_; }
    [[nodiscard]] int stages() const { return static_cast<int>(stages_.size()); }
    [[nodiscard]] int attempt() const { return attempt_; }
    [[nodiscard]] int attempts() const;
    /// Этап сейчас.
    [[nodiscard]] const Stage& current() const;
    /// Ступень «Усложнять» этапа сейчас (с 1); у этапа без правила — 0.
    [[nodiscard]] int step() const;
    /// Ступени игрока по этапам — после замеров хода; в профиль.
    [[nodiscard]] const std::vector<AdaptState>& adapt() const { return adapt_; }

    /// Замер этапа окончен и записан: итог по условию — в last().
    void finish(const RunRecord& run);
    /// Итог последнего законченного замера хода; не было — пусто.
    [[nodiscard]] const std::optional<StageResult>& last() const { return last_; }
    /// Попытка сейчас — повтор: итог прошлой попытки (что не выполнено);
    /// иначе пусто.
    [[nodiscard]] const std::optional<StageResult>& retry() const { return retry_; }
    /// Что после итога: без итога — повтор того же этапа.
    [[nodiscard]] Next next() const;
    /// «Дальше»: следующий этап или попытка, вариант — из rng; Done —
    /// ничего.
    void advance(Random& rng);
    /// Пройдено этапов: последний — по итогу его последнего замера.
    [[nodiscard]] int stages_passed() const;
    /// Сценарий пройден: все этапы.
    [[nodiscard]] bool passed() const { return stages_passed() == stages(); }
    /// Замеры хода по порядку — все попытки всех этапов.
    [[nodiscard]] const std::vector<StageRun>& runs() const { return runs_; }
    /// План.
    [[nodiscard]] const std::vector<Stage>& plan() const { return stages_; }

private:
    /// Вариант этапа сейчас — из rng.
    void pick(Random& rng);

    std::vector<Stage> stages_;
    bool composite_ = false;
    int stage_ = 0;
    int attempt_ = 1;
    MeasureOptions options_;
    std::optional<StageResult> last_;
    std::optional<StageResult> retry_;
    std::vector<StageRun> runs_;
    std::vector<AdaptState> adapt_;
};

}  // namespace aim::core
