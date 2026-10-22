#pragma once

// «Здоровье» (D-71, D-88, D-96): оценка формы реакции по сессиям
// стандартного замера здоровья против своей нормы — «не медицинский
// диагноз». Метод — docs/research/REACTION_HEALTH.md, «Предлагаемый метод»
// (М0–М10) с ответами автора; здесь — только счёт: что записать и как
// показать, решают файл (core/health_file.h) и экран.
//
//   сессия ──меры (М4)──► годность (М3) ──серия, привыкание, норма своего
//   времени суток (М5)──► устойчивый z (М6) ──► вердикт (М7)
//                                           └──► EWMA, совет врачу (М8)
//   годные сессии серии ──► тренд Тейла — Сена с бутстрепом (М9)

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/mouse.h"
#include "core/random.h"
#include "core/time.h"

namespace aim::core {

// ---- Протокол (М1, D-88) ----

/// Замер здоровья: 3 мин по умолчанию (как PVT-B) и 10 мин по выбору (как
/// PVT-10); у каждого своя норма.
enum class HealthProtocol : std::uint8_t { Short, Long };

/// Правила протокола.
struct HealthRules {
    Nanoseconds duration = 0;
    Nanoseconds pause_min = 0;  ///< пауза до сигнала — равномерно min…max
    Nanoseconds pause_max = 0;
    double lapse_ms = 0.0;  ///< провал — реакция не меньше
    int min_responses = 0;  ///< годной сессии — ответов не меньше (М3, Q2)
};
[[nodiscard]] const HealthRules& health_rules(HealthProtocol protocol);

/// Нет ответа столько — провал с реакцией 30 000 мс (М0).
inline constexpr Nanoseconds kHealthTimeout = ms(30'000);
/// Ответ быстрее — фальстарт (М0).
inline constexpr double kHealthAnticipationMs = 100.0;
/// После ответа реакция видна числом столько, пауза — от ответа (М1).
inline constexpr Nanoseconds kHealthFeedback = ms(1'000);

// ---- Сессия (М2) ----

enum class ProbeKind : std::uint8_t {
    Response,    ///< ответ после сигнала
    FalseStart,  ///< щелчок в паузе — «рано», новая пауза
    Timeout,     ///< 30 с без ответа — провал
};

/// Проба: время — от начала сессии, реакции — мс.
struct HealthProbe {
    ProbeKind kind = ProbeKind::Response;
    Nanoseconds signal = 0;  ///< кадр с сигналом показан; у фальстарта — 0
    Nanoseconds click = 0;       ///< щелчок; у провала — сигнал + 30 с
    double reaction_ms = 0.0;    ///< измеренная (D-12); у провала — 30 000
    double net_ms = 0.0;         ///< чистая (D-75, D-89) — в оценку
    double display_ms = 0.0;     ///< вычет вывода кадра
    double input_ms = 0.0;       ///< вычет опроса мыши
    double correction_ms = 0.0;  ///< поправка набора оборудования
    MouseButton button = MouseButton::Left;
    bool raw = false;  ///< время щелчка — из потока сырого ввода (D-24)

    friend bool operator==(const HealthProbe&, const HealthProbe&) = default;
};

/// Опрос перед замером (D-88, D-96): ответил — значение, пропустил — пусто.
struct HealthSurvey {
    std::optional<double> sleep_hours;  ///< часов сна прошлой ночью
    std::optional<int> sleepiness;      ///< сонливость 1–9 (KSS)
    bool caffeine = false;              ///< кофеин за 3 ч
    bool alcohol = false;               ///< алкоголь за 24 ч
    bool unwell = false;                ///< нездоровится

    friend bool operator==(const HealthSurvey&, const HealthSurvey&) = default;
};
/// Сонливость KSS — от и до.
inline constexpr int kSleepinessMin = 1;
inline constexpr int kSleepinessMax = 9;
/// Сон короче — недосып: сессия не в норме, а причиной (D-88).
inline constexpr double kShortSleepHours = 6.0;

struct HealthSession {
    LocalTime when;  ///< начало, местное время
    HealthProtocol protocol = HealthProtocol::Short;
    /// Серия игрока (D-88): новая — по его кнопке «Новая серия»; норма у
    /// каждой своя.
    int series = 1;
    /// Ключ оборудования: что программа знает о мониторе, мыши и времени
    /// щелчка; сменился — подсказка о новой серии.
    std::string hardware;
    bool complete = false;         ///< длительность не сокращена (Q1)
    double slow_frames_pct = 0.0;  ///< кадров сверх запаса, % (Q4, D-41)
    bool raw_input = false;  ///< время щелчка из сырого ввода было доступно (Q5)
    bool focus_lost = false;             ///< окно теряло фокус (Q6)
    bool resized = false;                ///< окно меняло размер (Q6)
    std::optional<HealthSurvey> survey;  ///< опрос был — ответы
    std::vector<HealthProbe> probes;

    friend bool operator==(const HealthSession&, const HealthSession&) = default;
};

// ---- Меры сессии (М4) ----

struct HealthMeasures {
    int responses = 0;     ///< n: ответы 100 мс … 30 с
    int stimuli = 0;       ///< N: ответы и провалы по таймауту
    int false_starts = 0;  ///< FS: щелчки в паузе и ответы быстрее 100 мс
    int lapses = 0;  ///< LAP: реакции не меньше порога и таймауты
    double median_ms = 0.0;      ///< MED — для показа
    double speed = 0.0;          ///< SPD: средняя 1000/RT, 1/с — для оценки
    double fastest_ms = 0.0;     ///< F10: средняя 10 % быстрых, мс
    double slowest_speed = 0.0;  ///< S10: средняя 1000/RT 10 % медленных, 1/с
    double cv = 0.0;             ///< разброс без провалов: sd / среднее
    double performance = 0.0;    ///< PS: 1 − (LAP + FS) / (N + FS)
    /// Ошибка внутри сессии — пол разброса нормы (М6): sd(1000/RT) / √n и
    /// 1,2533 · sd(RT) / √n.
    double speed_error = 0.0;
    double median_error_ms = 0.0;
    double raw_share = 0.0;  ///< щелчков с сырым временем — доля
};
[[nodiscard]] HealthMeasures measure_session(const HealthSession& session);

// ---- Годность (М3) ----

/// Почему сессия не оценивается: хранится, видна с причиной, в норму не идёт.
enum class HealthFlaw : std::uint8_t {
    Interrupted,      ///< замер прерван (Q1)
    FewResponses,     ///< ответов меньше, чем нужно (Q2)
    ManyFalseStarts,  ///< фальстартов больше 15 % (Q3)
    SlowFrames,       ///< кадров сверх запаса больше 1 % (Q4)
    NoRawTime,  ///< время щелчка не из сырого ввода у 5 % и больше (Q5)
    FocusLost,  ///< окно теряло фокус (Q6)
    Resized,    ///< окно меняло размер (Q6)
};
[[nodiscard]] std::vector<HealthFlaw> session_flaws(const HealthSession& session,
                                                    const HealthMeasures& measures);

/// Что игрок отметил в опросе — причина, а не норма (D-88).
enum class HealthCause : std::uint8_t { ShortSleep, Alcohol, Unwell };
[[nodiscard]] std::vector<HealthCause> survey_causes(const std::optional<HealthSurvey>& survey);

// ---- Время ----

/// Время суток — своя норма у каждого (D-88): утро 4–12, день 12–18,
/// вечер 18–4 ч.
enum class DayPart : std::uint8_t { Morning, Day, Evening };
[[nodiscard]] DayPart day_part(int hour);
/// Номер дня по календарю (1 января 1970 — 0): разница — дни между датами.
[[nodiscard]] int day_number(const LocalTime& when);

// ---- Норма (М5) ----

/// Правила нормы (D-88): первые сессии серии — привыкание; норма — 12
/// сессий (готова с 10) на 5+ днях за 7+ дней; текущая — за 60 дней.
inline constexpr int kHealthHabituation = 2;
inline constexpr int kHealthNormTarget = 12;
inline constexpr int kHealthNormMin = 10;
inline constexpr int kHealthNormDays = 5;
inline constexpr int kHealthNormSpanDays = 7;
inline constexpr int kHealthRecentDays = 60;

/// Какая норма у оценки: текущая (60 дней), а когда её нет — исходная.
enum class NormKind : std::uint8_t { None, Baseline, Current };

/// Норма для показа: середина каждой меры и разброс.
struct HealthNorm {
    NormKind kind = NormKind::None;
    int sessions = 0;
    double median_ms = 0.0;
    double speed = 0.0;
    double speed_scale = 0.0;
    double lapse_rate = 0.0;  ///< провалов на стимул
};

// ---- Отклонение (М6) и вердикт (М7) ----

/// z > 0 — хуже нормы; у счётов — только хуже (не меньше 0).
struct HealthDeviation {
    double speed = 0.0;    ///< SPD
    double slowest = 0.0;  ///< S10
    double fastest = 0.0;  ///< F10
    double median = 0.0;   ///< MED
    double cv = 0.0;
    double lapses = 0.0;        ///< LAP
    double false_starts = 0.0;  ///< FS
    /// Главный показатель: худший из скорости и провалов.
    [[nodiscard]] double main_score() const;
};

/// Пороги (D-88): 1,5 и 2,5 в обе стороны.
inline constexpr double kHealthWorse = 1.5;
inline constexpr double kHealthMuchWorse = 2.5;
/// z счёта — не больше: дальше Пуассон не различает.
inline constexpr double kHealthMaxZ = 8.0;

enum class HealthVerdict : std::uint8_t {
    NoVerdict,   ///< сессия негодна или норма ещё копится
    Usual,       ///< как обычно
    Worse,       ///< хуже обычного
    MuchWorse,   ///< заметно хуже
    Better,      ///< лучше обычного
    MuchBetter,  ///< заметно лучше
};
[[nodiscard]] HealthVerdict verdict_of(const HealthDeviation& d);

/// Узор мер — какой текст показать (М10).
enum class HealthNote : std::uint8_t {
    InNorm,         ///< в пределах обычной нормы
    SlowAndLapses,  ///< больше медленных ответов и провалов
    FastestSlower,  ///< медленнее только самые быстрые ответы
    ManyFalseStarts,  ///< много нажатий наугад — скорость ненадёжна
    Faster,           ///< быстрее нормы — не значит «здоровее»
    OddHour,          ///< необычное для этой нормы время суток
};
[[nodiscard]] std::vector<HealthNote> notes_of(const HealthDeviation& d, bool odd_hour);

// ---- EWMA (М8) ----

/// λ и граница EWMA: при z ~ N(0, 1) ложный сигнал — в среднем раз в
/// ~1010 сессий; сдвиг на 1σ ловится за ~11 сессий, на 2σ — за ~4
/// (tools/helpers/ewma_arl.py; docs/research/REACTION_HEALTH.md, М8).
inline constexpr double kEwmaLambda = 0.25;
inline constexpr double kEwmaLimit = 3.0;
/// Совет врачу — когда сигнал держится на сессиях стольких разных дней
/// подряд без причин из опроса (D-88).
inline constexpr int kDoctorDays = 3;
/// σ EWMA после t сессий.
[[nodiscard]] double ewma_sigma(int t);

// ---- Тренд (М9) ----

inline constexpr int kTrendSessions = 20;
inline constexpr int kTrendDays = 60;
inline constexpr int kBootstrapRounds = 2000;
/// Тренд — по последним сессиям нормы, не больше: бутстреп — 2000 раз по
/// парам сессий, при сотнях сессий экран «Здоровье» открывался бы секунды.
inline constexpr int kTrendMaxSessions = 150;

/// Наклон Тейла — Сена в месяц и 95 % доверительный интервал бутстрепа.
struct Slope {
    double per_month = 0.0;
    double low = 0.0;
    double high = 0.0;
    [[nodiscard]] bool contains_zero() const { return low <= 0.0 && high >= 0.0; }
};
struct HealthTrend {
    Slope median_ms;  ///< для показа
    Slope speed;  ///< для решения: интервал без нуля — изменение есть
    int sessions = 0;
    int days = 0;
};
/// Наклон Тейла — Сена точек (t, x): медиана наклонов всех пар с разным t;
/// пар нет — 0.
[[nodiscard]] double theil_sen(const std::vector<double>& t, const std::vector<double>& x);

// ---- Оценка серии ----

struct HealthAssessment {
    HealthMeasures measures;
    std::vector<HealthFlaw> flaws;
    std::vector<HealthCause> causes;
    DayPart part = DayPart::Day;
    bool habituation = false;  ///< первые годные сессии серии — привыкание
    bool in_norm = false;  ///< годна, без привыкания и без причин
    HealthNorm norm;
    /// Сессий своего времени суток ещё нужно до нормы; готова — 0.
    int norm_missing = 0;
    std::optional<HealthDeviation> deviation;
    HealthVerdict verdict = HealthVerdict::NoVerdict;
    std::vector<HealthNote> notes;
    bool odd_hour = false;  ///< начало дальше 2 ч от обычного часа нормы
    double ewma = 0.0;
    bool ewma_signal = false;  ///< стойкое ухудшение: EWMA выше границы
};

struct HealthReport {
    std::vector<HealthAssessment> sessions;  ///< по порядку сессий
    /// Совет обсудить с врачом (D-88): сигнал EWMA на сессиях kDoctorDays
    /// разных дней подряд, без причин из опроса.
    bool doctor = false;
    /// Неделя: медиана z скорости оценённых сессий за 7 дней до today.
    std::optional<double> week_z;
    std::optional<HealthTrend> trend;
};

/// Оценка сессий одной серии и протокола, по порядку времени; today — для
/// недели; rng — бутстреп тренда.
[[nodiscard]] HealthReport assess_series(const std::vector<HealthSession>& sessions,
                                         const LocalTime& today, Random& rng);

/// Сессии серии series протокола protocol из всех, по порядку файла.
[[nodiscard]] std::vector<HealthSession> series_sessions(const std::vector<HealthSession>& all,
                                                         int series, HealthProtocol protocol);

// ---- Статистика ----

/// Квантиль стандартного нормального распределения, p в (0, 1).
[[nodiscard]] double normal_quantile(double p);
/// P(X ≥ x) у X ~ Пуассон(mean); dispersion > 1 — отрицательное биномиальное
/// с той же средней и дисперсией mean · dispersion.
[[nodiscard]] double count_tail(int x, double mean, double dispersion = 1.0);

}  // namespace aim::core
