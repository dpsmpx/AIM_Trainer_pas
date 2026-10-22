// «Здоровье» (D-71, D-88, D-96): меры сессии, годность, нормы своего
// времени суток, устойчивый z, вердикт, EWMA и совет врачу, тренд — на
// рядах с известным ответом. Числа — посчитаны отдельно (Python,
// statistics.NormalDist и прямые суммы).

#include "core/health.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <vector>

namespace aim::core {
namespace {

// День offset от 1 сентября 2026 в час hour.
LocalTime at(int offset, int hour = 20, int minute = 0) {
    using namespace std::chrono;
    const year_month_day d{sys_days{year{2026} / September / 1} + days{offset}};
    return {.year = static_cast<int>(d.year()),
            .month = static_cast<int>(static_cast<unsigned>(d.month())),
            .day = static_cast<int>(static_cast<unsigned>(d.day())),
            .hour = hour,
            .minute = minute};
}

HealthProbe response(double rt) {
    return {.kind = ProbeKind::Response, .reaction_ms = rt, .net_ms = rt, .raw = true};
}

// Годная сессия ЗЗ-3: count ответов по rt мс, затем lapses ответов по 400 мс.
HealthSession session(LocalTime when, double rt, int count = 50, int lapses = 0) {
    HealthSession s;
    s.when = when;
    s.complete = true;
    s.raw_input = true;
    for (int i = 0; i < count; ++i)
        s.probes.push_back(response(rt));
    for (int i = 0; i < lapses; ++i)
        s.probes.push_back(response(400.0));
    return s;
}

HealthSurvey survey(std::optional<double> sleep, bool alcohol, bool unwell) {
    HealthSurvey s;
    s.sleep_hours = sleep;
    s.alcohol = alcohol;
    s.unwell = unwell;
    return s;
}

// Реакции нормы: середина скорости — ровно 4 1/с, MAD — 0,064016…
constexpr std::array<double, 10> kNormRt{240, 244, 248, 250, 250, 252, 256, 260, 246, 254};

// Две сессии привыкания и десять нормы — по одной в день с дня first в
// час hour.
std::vector<HealthSession> with_norm(int first = 0, int hour = 20) {
    std::vector<HealthSession> out{session(at(first, hour), 300.0),
                                   session(at(first + 1, hour), 300.0)};
    for (std::size_t i = 0; i < kNormRt.size(); ++i)
        out.push_back(session(at(first + 2 + static_cast<int>(i), hour), kNormRt.at(i)));
    return out;
}

// Сессии по порядку времени — как в файле.
std::vector<HealthSession> by_time(std::vector<HealthSession> s) {
    std::stable_sort(s.begin(), s.end(), [](const HealthSession& a, const HealthSession& b) {
        const auto key = [](const LocalTime& t) {
            return day_number(t) * 24 * 60 + t.hour * 60 + t.minute;
        };
        return key(a.when) < key(b.when);
    });
    return s;
}

HealthReport assess(const std::vector<HealthSession>& s, LocalTime today = at(60)) {
    EngineRandom rng(20261022);
    return assess_series(s, today, rng);
}

TEST(Health, ProtocolsAreThePvtOnes) {
    const HealthRules& s = health_rules(HealthProtocol::Short);
    EXPECT_EQ(s.duration, ms(180'000));
    EXPECT_EQ(s.pause_min, ms(1'000));
    EXPECT_EQ(s.pause_max, ms(4'000));
    EXPECT_DOUBLE_EQ(s.lapse_ms, 355.0);
    const HealthRules& l = health_rules(HealthProtocol::Long);
    EXPECT_EQ(l.duration, ms(600'000));
    EXPECT_EQ(l.pause_min, ms(2'000));
    EXPECT_EQ(l.pause_max, ms(10'000));
    EXPECT_DOUBLE_EQ(l.lapse_ms, 500.0);
}

TEST(Health, MeasuresOfAKnownSession) {
    HealthSession s;
    s.when = at(0);
    s.complete = true;
    for (const double rt : {200.0, 250.0, 300.0, 400.0})
        s.probes.push_back(response(rt));
    s.probes.push_back(response(50.0));  // быстрее 100 мс — фальстарт
    s.probes.push_back({.kind = ProbeKind::FalseStart});
    s.probes.push_back({.kind = ProbeKind::Timeout, .reaction_ms = 30'000, .net_ms = 30'000});
    const HealthMeasures m = measure_session(s);
    EXPECT_EQ(m.responses, 4);
    EXPECT_EQ(m.stimuli, 5);
    EXPECT_EQ(m.false_starts, 2);
    EXPECT_EQ(m.lapses, 2) << "400 мс и таймаут";
    EXPECT_DOUBLE_EQ(m.median_ms, 275.0);
    EXPECT_NEAR(m.speed, (5.0 + 4.0 + 1000.0 / 300.0 + 2.5) / 4.0, 1e-12);
    EXPECT_DOUBLE_EQ(m.fastest_ms, 200.0) << "10 % от четырёх — один";
    EXPECT_DOUBLE_EQ(m.slowest_speed, 2.5);
    EXPECT_NEAR(m.cv, 0.2, 1e-12) << "без провала: 200, 250, 300";
    EXPECT_NEAR(m.performance, 1.0 - 4.0 / 7.0, 1e-12);
}

TEST(Health, FlawsOfASession) {
    HealthSession s = session(at(0), 250.0, 44);
    s.complete = false;
    s.slow_frames_pct = 1.5;
    s.focus_lost = true;
    s.resized = true;
    s.probes.front().raw = false;
    s.probes.at(1).raw = false;
    s.probes.at(2).raw = false;
    for (int i = 0; i < 10; ++i)
        s.probes.push_back({.kind = ProbeKind::FalseStart, .raw = true});
    const std::vector<HealthFlaw> flaws = session_flaws(s, measure_session(s));
    EXPECT_EQ(flaws, (std::vector<HealthFlaw>{HealthFlaw::Interrupted, HealthFlaw::FewResponses,
                                              HealthFlaw::ManyFalseStarts, HealthFlaw::SlowFrames,
                                              HealthFlaw::NoRawTime, HealthFlaw::FocusLost,
                                              HealthFlaw::Resized}));
    // Без сырого ввода у системы (Linux) доля сырого времени не спрашивается.
    s.raw_input = false;
    EXPECT_EQ(std::count(flaws.begin(), flaws.end(), HealthFlaw::NoRawTime), 1);
    const std::vector<HealthFlaw> no_raw = session_flaws(s, measure_session(s));
    EXPECT_EQ(std::count(no_raw.begin(), no_raw.end(), HealthFlaw::NoRawTime), 0);
    EXPECT_TRUE(session_flaws(session(at(0), 250.0, 45), measure_session(session(at(0), 250.0, 45)))
                    .empty());
}

TEST(Health, SurveyCausesAreShortSleepAlcoholAndUnwell) {
    EXPECT_TRUE(survey_causes(std::nullopt).empty());
    HealthSurvey calm = survey(6.0, false, false);
    calm.sleepiness = 8;
    calm.caffeine = true;
    EXPECT_TRUE(survey_causes(calm).empty()) << "сонливость и кофеин — не причина исключать";
    EXPECT_EQ(survey_causes(survey(5.5, true, true)),
              (std::vector<HealthCause>{HealthCause::ShortSleep, HealthCause::Alcohol,
                                        HealthCause::Unwell}));
}

TEST(Health, DayPartsAndDayNumbers) {
    EXPECT_EQ(day_part(3), DayPart::Evening);
    EXPECT_EQ(day_part(4), DayPart::Morning);
    EXPECT_EQ(day_part(11), DayPart::Morning);
    EXPECT_EQ(day_part(12), DayPart::Day);
    EXPECT_EQ(day_part(17), DayPart::Day);
    EXPECT_EQ(day_part(18), DayPart::Evening);
    EXPECT_EQ(day_part(0), DayPart::Evening);
    EXPECT_EQ(day_number({.year = 1970, .month = 1, .day = 1}), 0);
    EXPECT_EQ(day_number({.year = 1969, .month = 12, .day = 31}), -1);
    EXPECT_EQ(day_number({.year = 2000, .month = 3, .day = 1}), 11'017);
    EXPECT_EQ(day_number({.year = 2026, .month = 10, .day = 22}), 20'748);
}

TEST(Health, NormalQuantileAndCountTails) {
    EXPECT_NEAR(normal_quantile(0.5), 0.0, 1e-12);
    EXPECT_NEAR(normal_quantile(0.975), 1.9599639845400536, 1e-9);
    EXPECT_NEAR(normal_quantile(0.9), 1.2815515655446008, 1e-9);
    EXPECT_NEAR(normal_quantile(1e-6), -4.753424308822899, 1e-8);
    EXPECT_NEAR(normal_quantile(1e-12), -7.034483825301132, 1e-7);
    EXPECT_DOUBLE_EQ(count_tail(0, 2.0), 1.0);
    EXPECT_NEAR(count_tail(1, 2.0), 0.8646647167633873, 1e-12);
    EXPECT_NEAR(count_tail(5, 2.0), 0.052653017343711084, 1e-12);
    EXPECT_NEAR(count_tail(30, 5.0) / 2.8175176155778998e-14, 1.0, 1e-9) << "дальний хвост";
    // Отрицательное биномиальное: среднее 2, дисперсия 4 — r = 2, p = ½.
    EXPECT_NEAR(count_tail(1, 2.0, 2.0), 0.75, 1e-12);
    EXPECT_NEAR(count_tail(6, 2.0, 2.0), 0.0625, 1e-12);
    EXPECT_DOUBLE_EQ(count_tail(1, 0.0), 0.0);
}

TEST(Health, HabituationThenNormThenVerdict) {
    std::vector<HealthSession> s = with_norm();
    s.insert(s.begin(), session(at(0, 19), 250.0, 30));  // негодная: мало ответов
    s.push_back(session(at(12), 250.0));
    const HealthReport r = assess(s);
    ASSERT_EQ(r.sessions.size(), 14U);
    EXPECT_FALSE(r.sessions[0].habituation) << "негодная — не привыкание";
    EXPECT_EQ(r.sessions[0].flaws, std::vector<HealthFlaw>{HealthFlaw::FewResponses});
    EXPECT_TRUE(r.sessions[1].habituation);
    EXPECT_TRUE(r.sessions[2].habituation);
    EXPECT_FALSE(r.sessions[2].in_norm);
    EXPECT_TRUE(r.sessions[3].in_norm);
    // Пока в норме меньше 10 — вердикта нет и видно, сколько осталось.
    EXPECT_EQ(r.sessions[3].verdict, HealthVerdict::NoVerdict);
    EXPECT_EQ(r.sessions[3].norm_missing, 10);
    EXPECT_EQ(r.sessions[12].norm_missing, 1);
    const HealthAssessment& last = r.sessions.back();
    EXPECT_EQ(last.norm.kind, NormKind::Current);
    EXPECT_EQ(last.norm.sessions, 10);
    EXPECT_DOUBLE_EQ(last.norm.speed, 4.0);
    EXPECT_EQ(last.norm_missing, 0);
    EXPECT_EQ(last.verdict, HealthVerdict::Usual);
    EXPECT_EQ(last.notes, std::vector<HealthNote>{HealthNote::InNorm});
}

TEST(Health, NormNeedsFiveDaysOverAWeek) {
    // Десять годных сессий за три дня — нормы ещё нет.
    std::vector<HealthSession> s{session(at(0), 300.0), session(at(0, 21), 300.0)};
    for (int i = 0; i < 10; ++i)
        s.push_back(
            session(at(1 + i / 4, 19, i % 4 * 10), kNormRt.at(static_cast<std::size_t>(i))));
    s.push_back(session(at(4), 250.0));
    const HealthReport r = assess(s);
    EXPECT_EQ(r.sessions.back().verdict, HealthVerdict::NoVerdict);
    EXPECT_EQ(r.sessions.back().norm_missing, 1);
}

TEST(Health, RobustZOfSpeedAgainstTheNorm) {
    std::vector<HealthSession> s = with_norm();
    s.push_back(session(at(12), 280.0));
    s.push_back(session(at(13), 262.0));
    s.push_back(session(at(14), 230.0));
    const HealthReport r = assess(s);
    // Нормы у трёх последних разные: в текущую входят и прежние годные.
    const HealthAssessment& slow = r.sessions.at(12);
    ASSERT_TRUE(slow.deviation);
    EXPECT_NEAR(slow.deviation.value_or(HealthDeviation{}).speed, 4.515522923050, 1e-9);
    EXPECT_DOUBLE_EQ(slow.deviation.value_or(HealthDeviation{}).lapses, 0.0);
    EXPECT_EQ(slow.verdict, HealthVerdict::MuchWorse);
    EXPECT_EQ(slow.notes, std::vector<HealthNote>{HealthNote::SlowAndLapses});
    // Против той же нормы — без сессии 280: только первые 10 + привыкание.
    std::vector<HealthSession> t = with_norm();
    t.push_back(session(at(12), 262.0));
    t.push_back(session(at(12, 21), 230.0));
    const HealthReport q = assess(t);
    EXPECT_NEAR(q.sessions.at(12).deviation.value_or(HealthDeviation{}).speed, 1.930299875502,
                1e-9);
    EXPECT_EQ(q.sessions.at(12).verdict, HealthVerdict::Worse);
    // 262 вошла в норму: у 230 норма из 11 сессий, середина — та же 4,0.
    EXPECT_EQ(q.sessions.at(13).norm.sessions, 11);
    EXPECT_EQ(q.sessions.at(13).verdict, HealthVerdict::MuchBetter);
    EXPECT_EQ(q.sessions.at(13).notes, std::vector<HealthNote>{HealthNote::Faster});
}

TEST(Health, LapsesCountByPoisson) {
    std::vector<HealthSession> s = with_norm();
    // 50 ответов по 250 мс и 6 провалов: в норме провалов нет — доля
    // ½ провала на 500 стимулов, p = 2,08e-11.
    s.push_back(session(at(12), 250.0, 44, 6));
    const HealthReport r = assess(s);
    const HealthAssessment& a = r.sessions.back();
    ASSERT_TRUE(a.deviation);
    EXPECT_NEAR(a.deviation.value_or(HealthDeviation{}).lapses, 6.598325500144322, 1e-6);
    EXPECT_EQ(a.verdict, HealthVerdict::MuchWorse);
}

TEST(Health, FalseStartsBlockBetterAndAreNamed) {
    std::vector<HealthSession> s = with_norm();
    HealthSession fast = session(at(12), 230.0);
    for (int i = 0; i < 6; ++i)
        fast.probes.push_back({.kind = ProbeKind::FalseStart, .raw = true});
    s.push_back(fast);
    const HealthReport r = assess(s);
    const HealthAssessment& a = r.sessions.back();
    ASSERT_TRUE(a.deviation);
    EXPECT_GE(a.deviation.value_or(HealthDeviation{}).false_starts, kHealthMuchWorse);
    EXPECT_EQ(a.verdict, HealthVerdict::Usual) << "быстро, но наугад — не «лучше»";
    EXPECT_EQ(a.notes, (std::vector<HealthNote>{HealthNote::InNorm, HealthNote::ManyFalseStarts}));
}

TEST(Health, EachTimeOfDayHasItsOwnNorm) {
    // Утром игрок медленнее: своя норма утра — 280 мс как обычно.
    std::vector<HealthSession> s = with_norm(0, 20);
    for (std::size_t i = 0; i < kNormRt.size(); ++i)
        s.push_back(session(at(2 + static_cast<int>(i), 8), kNormRt.at(i) + 30.0));
    s.push_back(session(at(20, 8), 280.0));
    s.push_back(session(at(20, 14), 250.0));
    s.push_back(session(at(20, 20), 250.0));
    const HealthReport r = assess(by_time(s));
    const auto n = r.sessions.size();
    EXPECT_EQ(r.sessions.at(n - 3).part, DayPart::Morning);
    EXPECT_EQ(r.sessions.at(n - 3).verdict, HealthVerdict::Usual);
    EXPECT_DOUBLE_EQ(r.sessions.at(n - 3).norm.median_ms, 280.0);
    // Днём сессий не было — нормы нет.
    EXPECT_EQ(r.sessions.at(n - 2).part, DayPart::Day);
    EXPECT_EQ(r.sessions.at(n - 2).verdict, HealthVerdict::NoVerdict);
    EXPECT_EQ(r.sessions.at(n - 2).norm_missing, kHealthNormMin);
    EXPECT_EQ(r.sessions.at(n - 1).verdict, HealthVerdict::Usual);
    EXPECT_DOUBLE_EQ(r.sessions.at(n - 1).norm.median_ms, 250.0);
}

TEST(Health, OddHourWithinTheSamePart) {
    std::vector<HealthSession> s = with_norm(0, 19);
    s.push_back(session(at(12, 23, 30), 250.0));
    s.push_back(session(at(13, 1), 250.0));  // после полуночи — тот же вечер
    s.push_back(session(at(14, 20), 250.0));
    const HealthReport r = assess(s);
    EXPECT_TRUE(r.sessions.at(12).odd_hour);
    EXPECT_EQ(r.sessions.at(12).notes,
              (std::vector<HealthNote>{HealthNote::InNorm, HealthNote::OddHour}));
    EXPECT_TRUE(r.sessions.at(13).odd_hour);
    EXPECT_FALSE(r.sessions.at(14).odd_hour);
}

TEST(Health, MarkedSessionsStayOutOfTheNormButAreJudged) {
    std::vector<HealthSession> s = with_norm();
    // Три медленные вечерние сессии «нездоровится» среди нормы: в норму
    // не входят.
    for (int i = 0; i < 3; ++i) {
        HealthSession ill = session(at(5, 21 + i), 320.0);
        ill.survey = survey(std::nullopt, false, true);
        s.insert(s.begin() + 6 + i, ill);
    }
    s.push_back(session(at(12), 250.0));
    HealthSession tired = session(at(13), 300.0);
    tired.survey = survey(4.0, false, false);
    s.push_back(tired);
    const HealthReport r = assess(s);
    EXPECT_FALSE(r.sessions.at(6).in_norm);
    EXPECT_EQ(r.sessions.at(6).causes, std::vector<HealthCause>{HealthCause::Unwell});
    const HealthAssessment& usual = r.sessions.at(r.sessions.size() - 2);
    EXPECT_EQ(usual.norm.sessions, 10);
    EXPECT_DOUBLE_EQ(usual.norm.speed, 4.0);
    EXPECT_EQ(usual.verdict, HealthVerdict::Usual);
    const HealthAssessment& last = r.sessions.back();
    EXPECT_EQ(last.verdict, HealthVerdict::MuchWorse);
    EXPECT_EQ(last.causes, std::vector<HealthCause>{HealthCause::ShortSleep});
    EXPECT_DOUBLE_EQ(last.ewma, 0.0) << "отмеченная — не в EWMA";
    EXPECT_FALSE(last.ewma_signal);
}

TEST(Health, BaselineWhenTheRecentNormIsGone) {
    // После 70 дней перерыва текущей нормы нет — оценка по исходной.
    std::vector<HealthSession> s = with_norm();
    s.push_back(session(at(85), 250.0));
    const HealthReport r = assess(s, at(85));
    EXPECT_EQ(r.sessions.back().norm.kind, NormKind::Baseline);
    EXPECT_EQ(r.sessions.back().verdict, HealthVerdict::Usual);
}

TEST(Health, EwmaSigmaAndPersistentWorsening) {
    EXPECT_NEAR(ewma_sigma(1), kEwmaLambda, 1e-12) << "первая — как одна сессия";
    EXPECT_NEAR(ewma_sigma(1000), std::sqrt(kEwmaLambda / (2.0 - kEwmaLambda)), 1e-12);
    std::vector<HealthSession> s = with_norm();
    for (int d = 12; d < 15; ++d)
        s.push_back(session(at(d), 280.0));
    const HealthReport r = assess(s);
    for (std::size_t i = 12; i < r.sessions.size(); ++i)
        EXPECT_TRUE(r.sessions[i].ewma_signal) << i;
    EXPECT_TRUE(r.doctor) << "сигнал на сессиях трёх разных дней подряд";
    // Два дня — ещё не совет; обычная сессия между ними — тоже.
    std::vector<HealthSession> two = with_norm();
    two.push_back(session(at(12), 280.0));
    two.push_back(session(at(12, 21), 280.0));
    two.push_back(session(at(13), 280.0));
    EXPECT_FALSE(assess(two).doctor);
    std::vector<HealthSession> broken = with_norm();
    broken.push_back(session(at(12), 280.0));
    broken.push_back(session(at(13), 280.0));
    broken.push_back(session(at(13, 21), 240.0));
    broken.push_back(session(at(13, 22), 240.0));
    broken.push_back(session(at(14), 280.0));
    EXPECT_FALSE(assess(broken).doctor);
}

TEST(Health, WeekIsTheMedianZOfSevenDays) {
    std::vector<HealthSession> s = with_norm();
    s.push_back(session(at(12), 262.0));
    s.push_back(session(at(20), 250.0));
    s.push_back(session(at(21), 250.0));
    const HealthReport r = assess(s, at(22));
    ASSERT_TRUE(r.week_z);
    // Сессии 20-го и 21-го дня — середина скорости нормы: z = 0.
    EXPECT_NEAR(r.week_z.value_or(1.0), 0.0, 1e-9);
    EXPECT_FALSE(assess(s, at(40)).week_z);
}

TEST(Health, TheilSenSlope) {
    EXPECT_NEAR(theil_sen({0, 1, 2, 3}, {0, 1, 2, 10}), (1.0 + 10.0 / 3.0) / 2.0, 1e-12);
    EXPECT_DOUBLE_EQ(theil_sen({1, 1}, {0, 5}), 0.0) << "пар с разным t нет";
}

TEST(Health, TrendNeedsTwentySessionsOverSixtyDays) {
    // Медиана растёт на 0,5 мс в день — 15 мс в месяц, с шумом ±3 мс.
    std::vector<HealthSession> s{session(at(0), 300.0), session(at(1), 300.0)};
    constexpr std::array<double, 5> kNoise{-3, 1, 3, -1, 0};
    for (int i = 0; i < 30; ++i)
        s.push_back(session(at(2 + i * 3),
                            250.0 + 0.5 * i * 3 + kNoise.at(static_cast<std::size_t>(i % 5))));
    const HealthReport r = assess(s, at(100));
    ASSERT_TRUE(r.trend);
    EXPECT_EQ(r.trend.value_or(HealthTrend{}).sessions, 30);
    EXPECT_EQ(r.trend.value_or(HealthTrend{}).days, 87);
    EXPECT_NEAR(r.trend.value_or(HealthTrend{}).median_ms.per_month, 15.0, 1.5);
    EXPECT_FALSE(r.trend.value_or(HealthTrend{}).median_ms.contains_zero());
    EXPECT_LT(r.trend.value_or(HealthTrend{}).speed.high, 0.0)
        << "скорость падает — изменение есть";
    // Ровный ряд — изменения не видно.
    std::vector<HealthSession> flat{session(at(0), 300.0), session(at(1), 300.0)};
    for (int i = 0; i < 30; ++i)
        flat.push_back(session(at(2 + i * 3), 250.0 + kNoise.at(static_cast<std::size_t>(i % 5))));
    const HealthReport f = assess(flat, at(100));
    ASSERT_TRUE(f.trend);
    EXPECT_TRUE(f.trend.value_or(HealthTrend{}).speed.contains_zero());
    // 19 сессий или меньше 60 дней — тренда нет.
    const std::vector<HealthSession> few(flat.begin(), flat.begin() + 21);
    EXPECT_FALSE(assess(few, at(100)).trend);
    std::vector<HealthSession> short_span{session(at(0), 300.0), session(at(1), 300.0)};
    for (int i = 0; i < 25; ++i)
        short_span.push_back(session(at(2 + i * 2), 250.0));
    EXPECT_FALSE(assess(short_span, at(100)).trend);
}

TEST(Health, SeriesSessionsKeepSeriesAndProtocol) {
    const HealthSession a = session(at(0), 250.0);
    HealthSession b = session(at(1), 250.0);
    b.series = 2;
    HealthSession c = session(at(2), 250.0);
    c.protocol = HealthProtocol::Long;
    const std::vector<HealthSession> all{a, b, c, a};
    EXPECT_EQ(series_sessions(all, 1, HealthProtocol::Short), (std::vector<HealthSession>{a, a}));
    EXPECT_EQ(series_sessions(all, 2, HealthProtocol::Short), std::vector<HealthSession>{b});
    EXPECT_EQ(series_sessions(all, 1, HealthProtocol::Long), std::vector<HealthSession>{c});
}

}  // namespace
}  // namespace aim::core
