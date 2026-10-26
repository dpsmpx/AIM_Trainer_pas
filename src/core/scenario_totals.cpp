#include "core/scenario_totals.h"

#include <format>

#include "core/catalog.h"
#include "core/game.h"
#include "core/runs.h"
#include "core/scenario_file.h"
#include "core/text.h"

namespace aim::core {

namespace {

constexpr std::size_t kFields = 13;
// Замеров и выстрелов в прохождении — не больше: иное — испорченная
// строка, а не прохождение.
constexpr int kMaxCount = 1'000'000;
// Главная мера — не дольше тайм-аута замера здоровья с запасом, мс.
constexpr double kMaxMedianMs = 100'000.0;

bool hex_key(std::string_view key) {
    return key.size() == 16 && key.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

}  // namespace

std::string scenario_runs_file_name(int profile) {
    return std::format("profile{}_scenario_runs.csv", profile);
}

std::string scenario_runs_header(std::string_view newline) {
    return std::format("{}{}{}{}", kScenarioRunsVersionLine, newline, kScenarioRunsHeader, newline);
}

ScenarioTotal scenario_total(const std::vector<Stage>& plan, const std::vector<StageRun>& runs,
                             int stages_passed, bool passed) {
    ScenarioTotal t;
    t.key = scenario_key(plan);
    t.passed = passed;
    t.stages = static_cast<int>(plan.size());
    t.stages_passed = stages_passed;
    t.runs = static_cast<int>(runs.size());
    std::vector<double> net;
    for (const StageRun& r : runs) {
        const GameSummary& s = r.run.summary;
        t.hits += s.hits;
        t.shots += s.shots;
        t.play_ms += s.duration_ms;
        net.insert(net.end(), s.net_ms.begin(), s.net_ms.end());
    }
    t.accuracy = t.shots > 0 ? 100.0 * t.hits / t.shots : 0.0;
    if (!net.empty()) t.median_net_ms = median(std::move(net));
    return t;
}

std::string scenario_run_line(const ScenarioTotal& t) {
    const std::string median = t.median_net_ms ? std::format("{:.1f}", *t.median_net_ms) : "";
    const std::string scenario = t.scenario == 0 ? "0" : scenario_ref(t.scenario);
    return std::format("{:04}-{:02}-{:02},{:02}:{:02}:{:02},{},{},{},{},{},{},{},{},{:.1f},{},{}",
                       t.when.year, t.when.month, t.when.day, t.when.hour, t.when.minute,
                       t.when.second, scenario, t.key, t.passed ? 1 : 0, t.stages, t.stages_passed,
                       t.runs, t.hits, t.shots, t.accuracy, median, t.play_ms);
}

std::optional<ScenarioTotal> parse_scenario_run_line(std::string_view line) {
    const std::vector<std::string_view> f = split(line, ',');
    if (f.size() != kFields) return std::nullopt;
    ScenarioTotal t;
    const std::optional<LocalTime> when = parse_when(f[0], f[1]);
    if (!when || !hex_key(f[3]) || (f[4] != "0" && f[4] != "1")) return std::nullopt;
    t.when = *when;
    t.key = std::string(f[3]);
    t.passed = f[4] == "1";
    const auto count = [](std::string_view s, int low, int& out) {
        const std::optional<int> v = parse_int(s);
        if (!v || *v < low || *v > kMaxCount) return false;
        out = *v;
        return true;
    };
    // Сценарий — словом предустановленного или номером своего (D-109).
    const std::optional<int> scenario =
        f[2] == "0" ? std::optional<int>(0) : parse_scenario_ref(f[2]);
    if (!scenario) return std::nullopt;
    t.scenario = *scenario;
    if (!count(f[5], 1, t.stages) || !count(f[6], 0, t.stages_passed) || !count(f[7], 1, t.runs) ||
        !count(f[8], 0, t.hits) || !count(f[9], 0, t.shots) || !count(f[12], 0, t.play_ms))
        return std::nullopt;
    if (t.stages > kMaxStages || t.stages_passed > t.stages ||
        t.passed != (t.stages_passed == t.stages))
        return std::nullopt;
    const std::optional<double> accuracy = parse_real(f[10]);
    if (!accuracy || *accuracy < 0.0 || *accuracy > 100.0) return std::nullopt;
    t.accuracy = *accuracy;
    if (!f[11].empty()) {
        const std::optional<double> median = parse_real(f[11]);
        if (!median || *median < 0.0 || *median > kMaxMedianMs) return std::nullopt;
        t.median_net_ms = median;
    }
    return t;
}

std::vector<ScenarioTotal> read_scenario_runs(std::string_view csv, std::size_t* skipped) {
    std::vector<ScenarioTotal> out;
    std::size_t bad = 0;
    for (const std::string_view line : split_lines(csv)) {
        if (line.empty() || line.starts_with('#') || line == kScenarioRunsHeader) continue;
        if (std::optional<ScenarioTotal> t = parse_scenario_run_line(line))
            out.push_back(std::move(*t));
        else
            ++bad;
    }
    if (skipped != nullptr) *skipped = bad;
    return out;
}

bool counts_for_scenario_record(const ScenarioTotal& total) {
    return total.passed && total.median_net_ms.has_value();
}

std::optional<std::size_t> scenario_record(const std::vector<ScenarioTotal>& totals,
                                           std::string_view key) {
    std::optional<std::size_t> best;
    for (std::size_t i = 0; i < totals.size(); ++i) {
        const ScenarioTotal& t = totals[i];
        if (t.key != key || !counts_for_scenario_record(t)) continue;
        // Годный — с мерой (counts_for_scenario_record): value_or не сработает.
        const double value = t.median_net_ms.value_or(0.0);
        if (!best || value < totals[*best].median_net_ms.value_or(0.0)) best = i;
    }
    return best;
}

ScenarioCounts scenario_counts(const std::vector<ScenarioTotal>& totals, std::string_view key) {
    ScenarioCounts c;
    for (const ScenarioTotal& t : totals) {
        if (t.key != key) continue;
        ++c.runs;
        if (t.passed) ++c.passed;
    }
    return c;
}

}  // namespace aim::core
