#include "core/scenario_run.h"

#include <utility>

namespace aim::core {

StageResult check_stage(const Stage& stage, const GameSummary& summary) {
    StageResult r;
    // Точность — доля попаданий в процентах: 80 из 100 — уже 80 %, без
    // шума деления.
    constexpr double kEpsilon = 1e-9;
    if (stage.pass_accuracy > 0 && accuracy_applies(summary.options))
        r.accuracy_failed = summary.accuracy < stage.pass_accuracy - kEpsilon;
    if (stage.pass_reaction_ms > 0)
        r.reaction_failed = summary.hits == 0 || summary.median_net_ms > stage.pass_reaction_ms;
    return r;
}

ScenarioRun::ScenarioRun(std::vector<Stage> stages) : stages_(std::move(stages)) {
    if (stages_.empty()) stages_.emplace_back();
    for (Stage& s : stages_)
        if (s.variants.empty()) s.variants.emplace_back();
    composite_ = aim::core::composite(stages_);
    options_ = normalized(stages_.front().variants.front());
}

int ScenarioRun::attempts() const {
    return has_condition(current()) ? current().attempts : 1;
}

const Stage& ScenarioRun::current() const {
    return stages_.at(static_cast<std::size_t>(stage_));
}

void ScenarioRun::pick(Random& rng) {
    const std::vector<MeasureOptions>& variants = current().variants;
    // Один вариант — генератор не трогается: начала замеров простого
    // сценария — те же, что до этапов.
    const int n = static_cast<int>(variants.size());
    const int i = n > 1 ? rng.between(0, n - 1) : 0;
    options_ = normalized(variants.at(static_cast<std::size_t>(i)));
}

void ScenarioRun::restart(Random& rng) {
    stage_ = 0;
    attempt_ = 1;
    last_.reset();
    retry_.reset();
    runs_.clear();
    pick(rng);
}

void ScenarioRun::finish(const RunRecord& run) {
    last_ = check_stage(current(), run.summary);
    runs_.push_back({.stage = stage_, .attempt = attempt_, .run = run, .result = *last_});
}

ScenarioRun::Next ScenarioRun::next() const {
    if (!last_) return Next::Repeat;
    if (last_->passed()) return stage_ + 1 < stages() ? Next::Stage : Next::Done;
    return attempt_ < attempts() ? Next::Repeat : Next::Done;
}

void ScenarioRun::advance(Random& rng) {
    switch (next()) {
        case Next::Stage:
            ++stage_;
            attempt_ = 1;
            retry_.reset();
            break;
        case Next::Repeat:
            // Без итога (замер брошен до конца) попытка не тратится.
            if (last_) ++attempt_;
            retry_ = last_;
            break;
        case Next::Done: return;
    }
    last_.reset();
    pick(rng);
}

int ScenarioRun::stages_passed() const {
    return stage_ + (last_ && last_->passed() ? 1 : 0);
}

}  // namespace aim::core
