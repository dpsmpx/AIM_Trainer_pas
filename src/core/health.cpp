#include "core/health.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <set>
#include <utility>

#include "core/game.h"

namespace aim::core {

namespace {

constexpr HealthRules kShortRules{.duration = ms(180'000),
                                  .pause_min = ms(1'000),
                                  .pause_max = ms(4'000),
                                  .lapse_ms = 355.0,
                                  .min_responses = 45};
constexpr HealthRules kLongRules{.duration = ms(600'000),
                                 .pause_min = ms(2'000),
                                 .pause_max = ms(10'000),
                                 .lapse_ms = 500.0,
                                 .min_responses = 70};

// Годность (М3): доли и пороги.
constexpr double kMaxFalseStartShare = 0.15;
constexpr double kMaxSlowFramesPct = 1.0;
constexpr double kMinRawShare = 0.95;
// Доля мер сессии, у которых пол разброса — от середины (М6).
constexpr double kRelativeFloor = 0.02;
// MAD — в σ нормального распределения; σ медианы — 1,2533 σ / √n.
constexpr double kMadToSigma = 1.4826;
constexpr double kMedianSigma = 1.2533;
// «Другое время суток» — дальше от обычного часа нормы (М5).
constexpr double kOddHourGap = 2.0;
// Вечер (18–4 ч) переходит через полночь: часы до 4 — как 24–28.
constexpr int kMorningFrom = 4;
constexpr int kDayFrom = 12;
constexpr int kEveningFrom = 18;
constexpr int kDaysPerMonth = 30;

double average(const std::vector<double>& v) {
    return v.empty() ? 0.0
                     : std::accumulate(v.begin(), v.end(), 0.0) / static_cast<double>(v.size());
}

// Выборочное стандартное отклонение; меньше двух значений — 0.
double sample_sd(const std::vector<double>& v) {
    if (v.size() < 2) return 0.0;
    const double m = average(v);
    double sum = 0.0;
    for (const double x : v)
        sum += (x - m) * (x - m);
    return std::sqrt(sum / static_cast<double>(v.size() - 1));
}

// Медиана абсолютных отклонений от медианы.
double mad(const std::vector<double>& v) {
    const double c = median(v);
    std::vector<double> d;
    d.reserve(v.size());
    for (const double x : v)
        d.push_back(std::abs(x - c));
    return median(std::move(d));
}

// Час начала — с минутами; у вечера часы после полуночи — за 24.
double clock_hour(const LocalTime& when) {
    double h = when.hour + when.minute / 60.0;
    if (day_part(when.hour) == DayPart::Evening && when.hour < kMorningFrom) h += 24.0;
    return h;
}

// Момент сессии в днях — для тренда: день и доля суток.
double day_time(const LocalTime& when) {
    return day_number(when) + (when.hour * 60.0 + when.minute) / (24.0 * 60.0);
}

// Персентиль q отсортированного ряда — ближайший ранг.
double percentile(const std::vector<double>& sorted, double q) {
    if (sorted.empty()) return 0.0;
    const auto at =
        static_cast<std::size_t>(std::lround(q * static_cast<double>(sorted.size() - 1)));
    return sorted.at(std::min(at, sorted.size() - 1));
}

// Сессия для нормы: что о ней известно заранее.
struct Facts {
    HealthMeasures m;
    std::vector<HealthFlaw> flaws;
    std::vector<HealthCause> causes;
    DayPart part = DayPart::Day;
    int day = 0;
    double hour = 0.0;
    bool valid = false;
    bool habituation = false;
    bool eligible = false;  // в норму: годна, не привыкание, без причин
};

// Норма из сессий set: готова ли (10+ на 5+ днях за 7+ дней).
bool norm_ready(const std::vector<std::size_t>& set, const std::vector<Facts>& f) {
    if (std::cmp_less(set.size(), kHealthNormMin)) return false;
    std::set<int> days;
    for (const std::size_t i : set)
        days.insert(f[i].day);
    return std::cmp_greater_equal(days.size(), kHealthNormDays) &&
           *days.rbegin() - *days.begin() + 1 >= kHealthNormSpanDays;
}

// Исходная норма времени суток part до сессии before: годные по порядку,
// пока их не 12 и норма не готова.
std::vector<std::size_t> baseline(const std::vector<Facts>& f, std::size_t before, DayPart part) {
    std::vector<std::size_t> set;
    for (std::size_t j = 0; j < before; ++j) {
        if (!f[j].eligible || f[j].part != part) continue;
        set.push_back(j);
        if (std::cmp_greater_equal(set.size(), kHealthNormTarget) && norm_ready(set, f)) break;
    }
    return set;
}

// Текущая норма: годные своего времени суток за 60 дней до сессии before.
std::vector<std::size_t> current(const std::vector<Facts>& f, std::size_t before, DayPart part) {
    std::vector<std::size_t> set;
    for (std::size_t j = 0; j < before; ++j)
        if (f[j].eligible && f[j].part == part && f[before].day - f[j].day <= kHealthRecentDays)
            set.push_back(j);
    return set;
}

// Устойчивый z меры: середина и разброс нормы с полом floor; direction —
// +1, когда больше — хуже.
double robust_z(double x, const std::vector<double>& norm, double floor, double direction) {
    const double c = median(norm);
    double s = std::max(kMadToSigma * mad(norm), floor);
    if (s <= 0.0) s = std::max(std::abs(c) * 1e-9, 1e-12);
    return direction * (x - c) / s;
}

// z счёта x на exposure стимулов против нормы: доля на стимул, Пуассон или
// отрицательное биномиальное при избыточном разбросе в норме.
double count_z(int x, int exposure, const std::vector<int>& counts,
               const std::vector<int>& exposures) {
    const double sum_counts = std::accumulate(counts.begin(), counts.end(), 0.0);
    const double sum_exposure = std::accumulate(exposures.begin(), exposures.end(), 0.0);
    if (sum_exposure <= 0.0 || exposure <= 0) return 0.0;
    // Нулей в норме бывает много: доля не меньше полсчёта на всю норму.
    const double rate = std::max(sum_counts, 0.5) / sum_exposure;
    double chi2 = 0.0;
    for (std::size_t b = 0; b < counts.size(); ++b) {
        const double expected = rate * exposures[b];
        if (expected > 0.0) chi2 += (counts[b] - expected) * (counts[b] - expected) / expected;
    }
    const double dispersion =
        counts.size() > 1 ? std::max(1.0, chi2 / static_cast<double>(counts.size() - 1)) : 1.0;
    const double p = count_tail(x, rate * exposure, dispersion);
    if (p >= 0.5) return 0.0;
    if (p <= 0.0) return kHealthMaxZ;
    // −Φ⁻¹(p), а не Φ⁻¹(1 − p): малое p без потери знаков.
    return std::clamp(-normal_quantile(p), 0.0, kHealthMaxZ);
}

HealthDeviation deviation_of(const Facts& s, const std::vector<std::size_t>& set,
                             const std::vector<Facts>& f) {
    std::vector<double> speed;
    std::vector<double> slowest;
    std::vector<double> fastest;
    std::vector<double> med;
    std::vector<double> cv;
    std::vector<double> speed_err;
    std::vector<double> med_err;
    std::vector<int> lapses;
    std::vector<int> false_starts;
    std::vector<int> stimuli;
    for (const std::size_t i : set) {
        const HealthMeasures& m = f[i].m;
        speed.push_back(m.speed);
        slowest.push_back(m.slowest_speed);
        fastest.push_back(m.fastest_ms);
        med.push_back(m.median_ms);
        cv.push_back(m.cv);
        speed_err.push_back(m.speed_error);
        med_err.push_back(m.median_error_ms);
        lapses.push_back(m.lapses);
        false_starts.push_back(m.false_starts);
        stimuli.push_back(m.stimuli);
    }
    const auto relative = [](const std::vector<double>& v) {
        return kRelativeFloor * std::abs(median(v));
    };
    const HealthMeasures& m = s.m;
    return {
        .speed = robust_z(m.speed, speed, median(speed_err), -1.0),
        .slowest = robust_z(m.slowest_speed, slowest, relative(slowest), -1.0),
        .fastest = robust_z(m.fastest_ms, fastest, relative(fastest), 1.0),
        .median = robust_z(m.median_ms, med, median(med_err), 1.0),
        .cv = robust_z(m.cv, cv, relative(cv), 1.0),
        .lapses = count_z(m.lapses, m.stimuli, lapses, stimuli),
        .false_starts = count_z(m.false_starts, m.stimuli, false_starts, stimuli),
    };
}

HealthNorm norm_of(NormKind kind, const std::vector<std::size_t>& set,
                   const std::vector<Facts>& f) {
    HealthNorm n{.kind = kind, .sessions = static_cast<int>(set.size())};
    std::vector<double> med;
    std::vector<double> speed;
    double lapses = 0.0;
    double stimuli = 0.0;
    for (const std::size_t i : set) {
        med.push_back(f[i].m.median_ms);
        speed.push_back(f[i].m.speed);
        lapses += f[i].m.lapses;
        stimuli += f[i].m.stimuli;
    }
    n.median_ms = median(med);
    n.speed = median(speed);
    n.speed_scale = kMadToSigma * mad(speed);
    n.lapse_rate = stimuli > 0.0 ? lapses / stimuli : 0.0;
    return n;
}

// Хвост P(X ≥ x) дискретного распределения с логарифмом вероятности log_pmf:
// выше середины — суммой хвоста, ниже — через дополнение.
template <typename LogPmf>
double tail(int x, double mean, LogPmf log_pmf) {
    if (x <= 0) return 1.0;
    if (static_cast<double>(x) > mean) {
        double sum = 0.0;
        for (int k = x;; ++k) {
            const double term = std::exp(log_pmf(k));
            sum += term;
            if (term < sum * 1e-15 || k > x + 100'000) break;
        }
        return std::min(1.0, sum);
    }
    double below = 0.0;
    for (int k = 0; k < x; ++k)
        below += std::exp(log_pmf(k));
    return std::clamp(1.0 - below, 0.0, 1.0);
}

}  // namespace

const HealthRules& health_rules(HealthProtocol protocol) {
    return protocol == HealthProtocol::Long ? kLongRules : kShortRules;
}

HealthMeasures measure_session(const HealthSession& session) {
    const HealthRules& rules = health_rules(session.protocol);
    HealthMeasures m;
    std::vector<double> v;
    int clicks = 0;
    int raw = 0;
    for (const HealthProbe& p : session.probes) {
        if (p.kind == ProbeKind::Timeout) {
            ++m.stimuli;
            ++m.lapses;
            continue;
        }
        ++clicks;
        if (p.raw) ++raw;
        // Ответ быстрее 100 мс — тоже фальстарт (М0).
        if (p.kind == ProbeKind::FalseStart || p.net_ms < kHealthAnticipationMs) {
            ++m.false_starts;
            continue;
        }
        ++m.stimuli;
        if (p.net_ms >= rules.lapse_ms) ++m.lapses;
        if (p.net_ms < to_ms(kHealthTimeout)) v.push_back(p.net_ms);
    }
    m.responses = static_cast<int>(v.size());
    m.raw_share = clicks > 0 ? static_cast<double>(raw) / clicks : 0.0;
    const int trials = m.stimuli + m.false_starts;
    m.performance =
        trials > 0 ? 1.0 - static_cast<double>(m.lapses + m.false_starts) / trials : 0.0;
    if (v.empty()) return m;
    std::sort(v.begin(), v.end());
    std::vector<double> speeds;
    speeds.reserve(v.size());
    for (const double rt : v)
        speeds.push_back(1000.0 / rt);
    m.median_ms = median(v);
    m.speed = average(speeds);
    // 10 % быстрых и медленных, не меньше одного (М4).
    const auto k = static_cast<std::size_t>(
        std::max<long>(1, std::lround(0.1 * static_cast<double>(v.size()))));
    const auto cut = static_cast<std::ptrdiff_t>(k);
    m.fastest_ms = average(std::vector<double>(v.begin(), v.begin() + cut));
    m.slowest_speed = average(std::vector<double>(speeds.end() - cut, speeds.end()));
    // Разброс — без провалов: они уже в LAP.
    std::vector<double> quick;
    for (const double rt : v)
        if (rt < rules.lapse_ms) quick.push_back(rt);
    const double quick_mean = average(quick);
    m.cv = quick_mean > 0.0 ? sample_sd(quick) / quick_mean : 0.0;
    const double root_n = std::sqrt(static_cast<double>(v.size()));
    m.speed_error = sample_sd(speeds) / root_n;
    m.median_error_ms = kMedianSigma * sample_sd(v) / root_n;
    return m;
}

std::vector<HealthFlaw> session_flaws(const HealthSession& session,
                                      const HealthMeasures& measures) {
    std::vector<HealthFlaw> out;
    if (!session.complete) out.push_back(HealthFlaw::Interrupted);
    if (measures.responses < health_rules(session.protocol).min_responses)
        out.push_back(HealthFlaw::FewResponses);
    const int trials = measures.stimuli + measures.false_starts;
    if (trials > 0 && static_cast<double>(measures.false_starts) / trials > kMaxFalseStartShare)
        out.push_back(HealthFlaw::ManyFalseStarts);
    if (session.slow_frames_pct > kMaxSlowFramesPct) out.push_back(HealthFlaw::SlowFrames);
    if (session.raw_input && measures.raw_share < kMinRawShare)
        out.push_back(HealthFlaw::NoRawTime);
    if (session.focus_lost) out.push_back(HealthFlaw::FocusLost);
    if (session.resized) out.push_back(HealthFlaw::Resized);
    return out;
}

std::vector<HealthCause> survey_causes(const std::optional<HealthSurvey>& survey) {
    std::vector<HealthCause> out;
    if (!survey) return out;
    if (survey->sleep_hours && *survey->sleep_hours < kShortSleepHours)
        out.push_back(HealthCause::ShortSleep);
    if (survey->alcohol) out.push_back(HealthCause::Alcohol);
    if (survey->unwell) out.push_back(HealthCause::Unwell);
    return out;
}

DayPart day_part(int hour) {
    if (hour >= kMorningFrom && hour < kDayFrom) return DayPart::Morning;
    if (hour >= kDayFrom && hour < kEveningFrom) return DayPart::Day;
    return DayPart::Evening;
}

int day_number(const LocalTime& when) {
    // Дни от 1 января 1970 по григорианскому календарю (days_from_civil,
    // H. Hinnant).
    const int y = when.year - (when.month <= 2 ? 1 : 0);
    const int era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = y - era * 400;
    const int mp = (when.month + 9) % 12;
    const int doy = (153 * mp + 2) / 5 + when.day - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146'097 + doe - 719'468;
}

double HealthDeviation::main_score() const {
    return std::max(speed, lapses);
}

HealthVerdict verdict_of(const HealthDeviation& d) {
    const double g = d.main_score();
    if (g >= kHealthMuchWorse) return HealthVerdict::MuchWorse;
    if (g >= kHealthWorse) return HealthVerdict::Worse;
    // «Лучше» — только когда фальстартов не больше обычного: быстрые
    // нажатия наугад скорость не улучшают (М7).
    if (d.false_starts < kHealthWorse) {
        if (d.speed <= -kHealthMuchWorse) return HealthVerdict::MuchBetter;
        if (d.speed <= -kHealthWorse) return HealthVerdict::Better;
    }
    return HealthVerdict::Usual;
}

std::vector<HealthNote> notes_of(const HealthDeviation& d, bool odd_hour) {
    std::vector<HealthNote> out;
    switch (verdict_of(d)) {
        case HealthVerdict::Worse:
        case HealthVerdict::MuchWorse: out.push_back(HealthNote::SlowAndLapses); break;
        case HealthVerdict::Better:
        case HealthVerdict::MuchBetter: out.push_back(HealthNote::Faster); break;
        case HealthVerdict::Usual:
        case HealthVerdict::NoVerdict:
            out.push_back(d.fastest >= kHealthWorse ? HealthNote::FastestSlower
                                                    : HealthNote::InNorm);
            break;
    }
    if (d.false_starts >= kHealthMuchWorse) out.push_back(HealthNote::ManyFalseStarts);
    if (odd_hour) out.push_back(HealthNote::OddHour);
    return out;
}

double ewma_sigma(int t) {
    const double keep = std::pow(1.0 - kEwmaLambda, 2.0 * t);
    return std::sqrt(kEwmaLambda / (2.0 - kEwmaLambda) * (1.0 - keep));
}

double theil_sen(const std::vector<double>& t, const std::vector<double>& x) {
    std::vector<double> slopes;
    for (std::size_t i = 0; i < t.size(); ++i)
        for (std::size_t j = i + 1; j < t.size(); ++j)
            if (t[j] != t[i]) slopes.push_back((x[j] - x[i]) / (t[j] - t[i]));
    return median(std::move(slopes));
}

HealthReport assess_series(const std::vector<HealthSession>& sessions, const LocalTime& today,
                           Random& rng) {
    std::vector<Facts> f(sessions.size());
    int valid_seen = 0;
    for (std::size_t i = 0; i < sessions.size(); ++i) {
        const HealthSession& s = sessions[i];
        Facts& x = f[i];
        x.m = measure_session(s);
        x.flaws = session_flaws(s, x.m);
        x.causes = survey_causes(s.survey);
        x.part = day_part(s.when.hour);
        x.day = day_number(s.when);
        x.hour = clock_hour(s.when);
        x.valid = x.flaws.empty();
        // Привыкание — первые годные сессии серии, в любое время суток.
        x.habituation = x.valid && valid_seen < kHealthHabituation;
        if (x.valid) ++valid_seen;
        x.eligible = x.valid && !x.habituation && x.causes.empty();
    }

    HealthReport report;
    report.sessions.resize(sessions.size());
    double e = 0.0;
    int ewma_t = 0;
    // Сигнал EWMA подряд: дни этих сессий.
    std::set<int> signal_days;
    for (std::size_t i = 0; i < sessions.size(); ++i) {
        const Facts& x = f[i];
        HealthAssessment& a = report.sessions[i];
        a.measures = x.m;
        a.flaws = x.flaws;
        a.causes = x.causes;
        a.part = x.part;
        a.habituation = x.habituation;
        a.in_norm = x.eligible;
        const std::vector<std::size_t> base = baseline(f, i, x.part);
        const std::vector<std::size_t> recent = current(f, i, x.part);
        const bool recent_ready = norm_ready(recent, f);
        const bool base_ready = norm_ready(base, f);
        if (!recent_ready && !base_ready) {
            a.norm_missing = std::max(kHealthNormMin - static_cast<int>(base.size()), 1);
            continue;
        }
        const std::vector<std::size_t>& set = recent_ready ? recent : base;
        a.norm = norm_of(recent_ready ? NormKind::Current : NormKind::Baseline, set, f);
        if (!x.valid) continue;
        std::vector<double> hours;
        hours.reserve(set.size());
        for (const std::size_t j : set)
            hours.push_back(f[j].hour);
        a.odd_hour = std::abs(x.hour - median(hours)) > kOddHourGap;
        const HealthDeviation d = deviation_of(x, set, f);
        a.deviation = d;
        a.verdict = verdict_of(d);
        a.notes = notes_of(d, a.odd_hour);
        // EWMA — по оценённым сессиям без причин из опроса: совет врачу —
        // только о том, чего опрос не объясняет (D-88).
        if (!x.causes.empty()) continue;
        ++ewma_t;
        e = kEwmaLambda * d.speed + (1.0 - kEwmaLambda) * e;
        a.ewma = e;
        a.ewma_signal = e >= kEwmaLimit * ewma_sigma(ewma_t);
        if (a.ewma_signal)
            signal_days.insert(x.day);
        else
            signal_days.clear();
    }
    report.doctor = std::cmp_greater_equal(signal_days.size(), kDoctorDays);

    // Неделя: медиана z скорости оценённых сессий за 7 дней до today.
    const int now = day_number(today);
    std::vector<double> week;
    for (std::size_t i = 0; i < sessions.size(); ++i)
        if (report.sessions[i].deviation && now - f[i].day < 7 && f[i].day <= now)
            week.push_back(report.sessions[i].deviation->speed);
    if (!week.empty()) report.week_z = median(week);

    // Тренд (М9): сессии нормы — годные, без привыкания и причин.
    std::vector<double> t;
    std::vector<double> med;
    std::vector<double> speed;
    for (std::size_t i = 0; i < sessions.size(); ++i) {
        if (!f[i].eligible) continue;
        t.push_back(day_time(sessions[i].when));
        med.push_back(f[i].m.median_ms);
        speed.push_back(f[i].m.speed);
    }
    if (std::cmp_greater(t.size(), kTrendMaxSessions)) {
        const auto drop = static_cast<std::ptrdiff_t>(t.size()) - kTrendMaxSessions;
        t.erase(t.begin(), t.begin() + drop);
        med.erase(med.begin(), med.begin() + drop);
        speed.erase(speed.begin(), speed.begin() + drop);
    }
    if (std::cmp_less(t.size(), kTrendSessions) || t.back() - t.front() < kTrendDays) return report;
    HealthTrend trend{.median_ms = {.per_month = kDaysPerMonth * theil_sen(t, med)},
                      .speed = {.per_month = kDaysPerMonth * theil_sen(t, speed)},
                      .sessions = static_cast<int>(t.size()),
                      .days = static_cast<int>(std::lround(t.back() - t.front()))};
    std::vector<double> med_slopes;
    std::vector<double> speed_slopes;
    med_slopes.reserve(kBootstrapRounds);
    speed_slopes.reserve(kBootstrapRounds);
    std::vector<double> bt(t.size());
    std::vector<double> bm(t.size());
    std::vector<double> bs(t.size());
    const int last = static_cast<int>(t.size()) - 1;
    for (int round = 0; round < kBootstrapRounds; ++round) {
        for (std::size_t k = 0; k < t.size(); ++k) {
            const auto j = static_cast<std::size_t>(rng.between(0, last));
            bt[k] = t[j];
            bm[k] = med[j];
            bs[k] = speed[j];
        }
        med_slopes.push_back(kDaysPerMonth * theil_sen(bt, bm));
        speed_slopes.push_back(kDaysPerMonth * theil_sen(bt, bs));
    }
    std::sort(med_slopes.begin(), med_slopes.end());
    std::sort(speed_slopes.begin(), speed_slopes.end());
    trend.median_ms.low = percentile(med_slopes, 0.025);
    trend.median_ms.high = percentile(med_slopes, 0.975);
    trend.speed.low = percentile(speed_slopes, 0.025);
    trend.speed.high = percentile(speed_slopes, 0.975);
    report.trend = trend;
    return report;
}

std::vector<HealthSession> series_sessions(const std::vector<HealthSession>& all, int series,
                                           HealthProtocol protocol) {
    std::vector<HealthSession> out;
    for (const HealthSession& s : all)
        if (s.series == series && s.protocol == protocol) out.push_back(s);
    return out;
}

double normal_quantile(double p) {
    // Рациональное приближение (P. J. Acklam) и шаг Галлея по erfc —
    // ошибка меньше 1e-12 на (0, 1).
    constexpr std::array<double, 6> a{-3.969683028665376e+01, 2.209460984245205e+02,
                                      -2.759285104469687e+02, 1.383577518672690e+02,
                                      -3.066479806614716e+01, 2.506628277459239e+00};
    constexpr std::array<double, 5> b{-5.447609879822406e+01, 1.615858368580409e+02,
                                      -1.556989798598866e+02, 6.680131188771972e+01,
                                      -1.328068155288572e+01};
    constexpr std::array<double, 6> c{-7.784894002430293e-03, -3.223964580411365e-01,
                                      -2.400758277161838e+00, -2.549732539343734e+00,
                                      4.374664141464968e+00,  2.938163982698783e+00};
    constexpr std::array<double, 4> d{7.784695709041462e-03, 3.224671290700398e-01,
                                      2.445134137142996e+00, 3.754408661907416e+00};
    constexpr double kLow = 0.02425;
    p = std::clamp(p, 1e-300, 1.0 - 1e-16);
    double x = 0.0;
    if (p < kLow) {
        const double q = std::sqrt(-2.0 * std::log(p));
        x = (((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
            ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
    } else if (p <= 1.0 - kLow) {
        const double q = p - 0.5;
        const double r = q * q;
        x = (((((a[0] * r + a[1]) * r + a[2]) * r + a[3]) * r + a[4]) * r + a[5]) * q /
            (((((b[0] * r + b[1]) * r + b[2]) * r + b[3]) * r + b[4]) * r + 1.0);
    } else {
        const double q = std::sqrt(-2.0 * std::log(1.0 - p));
        x = -(((((c[0] * q + c[1]) * q + c[2]) * q + c[3]) * q + c[4]) * q + c[5]) /
            ((((d[0] * q + d[1]) * q + d[2]) * q + d[3]) * q + 1.0);
    }
    const double err = 0.5 * std::erfc(-x / std::numbers::sqrt2) - p;
    const double u = err * std::sqrt(2.0 * std::numbers::pi) * std::exp(x * x / 2.0);
    return x - u / (1.0 + x * u / 2.0);
}

double count_tail(int x, double mean, double dispersion) {
    if (x <= 0) return 1.0;
    if (mean <= 0.0) return 0.0;
    if (dispersion <= 1.0) {
        const double log_mean = std::log(mean);
        return tail(x, mean, [&](int k) { return -mean + k * log_mean - std::lgamma(k + 1.0); });
    }
    // Отрицательное биномиальное: среднее mean, дисперсия mean · dispersion.
    const double r = mean / (dispersion - 1.0);
    const double p = 1.0 / dispersion;
    const double log_p = std::log(p);
    const double log_q = std::log1p(-p);
    const double lg_r = std::lgamma(r);
    return tail(x, mean, [&](int k) {
        return std::lgamma(k + r) - lg_r - std::lgamma(k + 1.0) + r * log_p + k * log_q;
    });
}

}  // namespace aim::core
