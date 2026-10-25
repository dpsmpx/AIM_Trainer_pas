#include "core/records.h"

#include <algorithm>
#include <map>

#include "core/rules.h"

namespace aim::core {

Primary primary_of(const MeasureOptions& options) {
    // Стрейф (D-103) — удержание прицела; выглядывание — замер реакции, как
    // смена цвета (D-58).
    if (options.stimulus == Stimulus::Peek && normalized(options).strafe != Strafe::None)
        return Primary::Hold;
    if (is_signal(options.stimulus) || options.stimulus == Stimulus::Peek) return Primary::Reaction;
    return Primary::Score;
}

bool lower_is_better(const MeasureOptions& options) {
    return primary_of(options) == Primary::Reaction;
}

double primary_value(const GameSummary& summary) {
    // Реакция — главным числом, чистая (D-75).
    switch (primary_of(summary.options)) {
        case Primary::Reaction: return summary.median_net_ms;
        case Primary::Hold: return summary.hold_pct;
        case Primary::Score: break;
    }
    return static_cast<double>(summary.score);
}

bool has_primary(const GameSummary& summary) {
    // Удержание — по оценённым заходам: засчитанным или ушедшим.
    switch (primary_of(summary.options)) {
        case Primary::Reaction: return summary.hits > 0;
        case Primary::Hold: return summary.tracked + summary.expired > 0;
        case Primary::Score: break;
    }
    return true;
}

bool counts_for_record(const GameSummary& summary) {
    switch (primary_of(summary.options)) {
        case Primary::Reaction: return summary.shots >= kRecordMinShots && summary.hits > 0;
        case Primary::Hold: return has_primary(summary);
        case Primary::Score: break;
    }
    return summary.score > 0;
}

bool better(const GameSummary& a, const GameSummary& b) {
    const bool a_counts = counts_for_record(a);
    const bool b_counts = counts_for_record(b);
    if (a_counts != b_counts) return a_counts;
    if (!a_counts) return false;
    return lower_is_better(a.options) ? primary_value(a) < primary_value(b)
                                      : primary_value(a) > primary_value(b);
}

namespace {

Averages average_of(const std::vector<RunRecord>& runs, const std::vector<std::size_t>& picked) {
    Averages avg;
    int with_hits = 0;
    int with_primary = 0;
    double primary = 0.0;
    for (const std::size_t i : picked) {
        const GameSummary& s = runs[i].summary;
        ++avg.runs;
        avg.score += s.score;
        avg.accuracy += s.accuracy;
        avg.precision += s.precision;
        // Замер реакции без реакций медианы не имеет (D-59).
        if (has_primary(s)) {
            ++with_primary;
            primary += primary_value(s);
        }
        if (s.hits > 0) {
            ++with_hits;
            avg.avg_reaction_ms += s.avg_net_ms;
            avg.median_reaction_ms += s.median_net_ms;
        }
    }
    if (avg.runs > 0) {
        avg.score /= avg.runs;
        avg.accuracy /= avg.runs;
        avg.precision /= avg.runs;
    }
    if (with_primary > 0) avg.primary = primary / with_primary;
    if (with_hits > 0) {
        avg.avg_reaction_ms /= with_hits;
        avg.median_reaction_ms /= with_hits;
    }
    return avg;
}

ComboStats stats_of(const std::vector<RunRecord>& runs, const std::vector<std::size_t>& of_combo,
                    const std::string& key, const MeasureOptions& options, int average_runs) {
    ComboStats stats;
    stats.key = key;
    stats.options = normalized(options);
    stats.runs = static_cast<int>(of_combo.size());
    for (const std::size_t i : of_combo) {
        if (!stats.best || better(runs[i].summary, runs[*stats.best].summary)) stats.best = i;
    }
    if (stats.best && !counts_for_record(runs[*stats.best].summary)) stats.best.reset();
    if (!of_combo.empty()) stats.last = of_combo.back();
    const auto n =
        static_cast<std::size_t>(std::clamp(average_runs, kMinAverageRuns, kMaxAverageRuns));
    const std::size_t from = of_combo.size() > n ? of_combo.size() - n : 0;
    stats.average =
        average_of(runs, {of_combo.begin() + static_cast<std::ptrdiff_t>(from), of_combo.end()});
    return stats;
}

}  // namespace

ComboStats combo_stats(const std::vector<RunRecord>& runs, const MeasureOptions& options,
                       int average_runs) {
    const std::string key = options_key(options);
    std::vector<std::size_t> of_combo;
    for (std::size_t i = 0; i < runs.size(); ++i)
        if (options_key(runs[i].summary.options) == key) of_combo.push_back(i);
    return stats_of(runs, of_combo, key, options, average_runs);
}

std::vector<ComboStats> all_combo_stats(const std::vector<RunRecord>& runs, int average_runs) {
    std::map<std::string, std::vector<std::size_t>> by_key;
    for (std::size_t i = 0; i < runs.size(); ++i)
        by_key[options_key(runs[i].summary.options)].push_back(i);
    std::vector<ComboStats> all;
    all.reserve(by_key.size());
    for (const auto& [key, of_combo] : by_key)
        all.push_back(
            stats_of(runs, of_combo, key, runs[of_combo.front()].summary.options, average_runs));
    std::sort(all.begin(), all.end(),
              [](const ComboStats& a, const ComboStats& b) { return a.last > b.last; });
    return all;
}

std::optional<double> decision_ms(const std::vector<RunRecord>& runs, const GameSummary& summary) {
    const MeasureOptions& o = summary.options;
    if (o.stimulus != Stimulus::Screen || o.choice == Buttons::Left || !has_primary(summary))
        return std::nullopt;
    MeasureOptions simple = o;
    simple.choice = Buttons::Left;
    const ComboStats st = combo_stats(runs, simple, kMinAverageRuns);
    if (!st.best) return std::nullopt;
    return primary_value(summary) - primary_value(runs.at(*st.best).summary);
}

std::vector<std::size_t> combo_runs(const std::vector<RunRecord>& runs,
                                    const MeasureOptions& options) {
    const std::string key = options_key(options);
    std::vector<std::size_t> out;
    for (std::size_t i = runs.size(); i-- > 0;)
        if (options_key(runs[i].summary.options) == key) out.push_back(i);
    return out;
}

std::vector<std::size_t> best_runs(const std::vector<RunRecord>& runs,
                                   const MeasureOptions& options, std::size_t count) {
    const std::string key = options_key(options);
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < runs.size(); ++i)
        if (options_key(runs[i].summary.options) == key && counts_for_record(runs[i].summary))
            out.push_back(i);
    // Устойчиво: из равных первым остаётся сыгранный раньше — он и рекорд.
    std::stable_sort(out.begin(), out.end(), [&](std::size_t a, std::size_t b) {
        return better(runs[a].summary, runs[b].summary);
    });
    if (out.size() > count) out.resize(count);
    return out;
}

std::vector<double> recent_primary(const std::vector<RunRecord>& runs,
                                   const MeasureOptions& options, std::size_t count) {
    const std::string key = options_key(options);
    std::vector<double> out;
    for (auto it = runs.rbegin(); it != runs.rend() && out.size() < count; ++it)
        if (options_key(it->summary.options) == key && has_primary(it->summary))
            out.push_back(primary_value(it->summary));
    std::reverse(out.begin(), out.end());
    return out;
}

}  // namespace aim::core
