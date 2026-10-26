#include "core/scenario_run.h"

#include <utility>

namespace aim::core {

StageResult check_stage(const Stage& stage, const GameSummary& summary) {
    StageResult r;
    // Точность — доля попаданий в процентах: 80 из 100 — уже 80 %, без
    // шума деления.
    constexpr double kEpsilon = 1e-9;
    const MeasureOptions& o = summary.options;
    if (stage.pass_accuracy > 0 && accuracy_applies(o))
        r.accuracy_failed = summary.accuracy < stage.pass_accuracy - kEpsilon;
    if (stage.pass_reaction_ms > 0 && reaction_applies(o))
        r.reaction_failed = summary.hits == 0 || summary.median_net_ms > stage.pass_reaction_ms;
    if (stage.pass_hold > 0 && hold_applies(o))
        r.hold_failed = summary.hold_pct < stage.pass_hold - kEpsilon;
    return r;
}

bool adapt_success(const Stage& stage, const GameSummary& summary) {
    if (judged(stage, summary.options)) return check_stage(stage, summary).passed();
    Stage fallback = stage_of(summary.options);
    set_default_condition(fallback);
    return check_stage(fallback, summary).passed();
}

ScenarioRun::ScenarioRun(std::vector<Stage> stages, std::vector<AdaptState> adapt)
    : stages_(std::move(stages)), adapt_(std::move(adapt)) {
    if (stages_.empty()) stages_.emplace_back();
    for (Stage& s : stages_)
        if (s.variants.empty()) s.variants.emplace_back();
    // Ступени — по этапам и к их правилам: чужие и лишние — заново.
    adapt_.resize(stages_.size());
    for (std::size_t i = 0; i < stages_.size(); ++i)
        if (stages_[i].adapt.active())
            adapt_sync(adapt_[i], stages_[i].adapt);
        else
            adapt_[i] = {};
    composite_ = aim::core::composite(stages_);
    options_ = normalized(at_step(stages_.front().variants.front(), stages_.front().adapt, step()));
}

int ScenarioRun::step() const {
    return current().adapt.active() ? adapt_.at(static_cast<std::size_t>(stage_)).step : 0;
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
    options_ =
        normalized(at_step(variants.at(static_cast<std::size_t>(i)), current().adapt, step()));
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
    const int played = step();
    // Ступень — «лесенкой» по итогу замера (D-100): следующий замер этапа —
    // на новой.
    if (current().adapt.active())
        adapt_after(adapt_.at(static_cast<std::size_t>(stage_)), current().adapt,
                    adapt_success(current(), run.summary));
    runs_.push_back({.stage = stage_,
                     .attempt = attempt_,
                     .run = run,
                     .result = *last_,
                     .step = played,
                     .step_after = step()});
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
