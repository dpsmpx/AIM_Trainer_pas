#pragma once

// Замер — по опциям конструктора (core/measure.h, D-37; docs/ARCHITECTURE.md,
// §12):
//
//   * стимул — цель на поле или смена цвета окна;
//   * реакция — от показа первого кадра со стимулом до времени щелчка (D-12);
//   * серию обрывает промах и истёкшая обычная цель (D-14);
//   * щелчки разбираются до обновления кадра и по своему времени: щелчок,
//     сделанный до истечения цели, засчитывается по ней (AUD-03);
//   * паузы нет: замер идёт непрерывно (D-40);
//   * конец — по жизням, по времени, на бомбе или по слову игрока.
//
// Что видно игроку и слышно — события (take_events). Достижения по ним —
// core/profile.h.

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/health.h"
#include "core/latency.h"
#include "core/measure.h"
#include "core/mouse.h"
#include "core/peek.h"
#include "core/random.h"
#include "core/rules.h"
#include "core/target.h"
#include "core/time.h"

namespace aim::core {

enum class GameEventKind : std::uint8_t {
    Hit,  ///< попадание щелчком; у замера на цвет — реакция на смену цвета
    Miss,  ///< промах щелчком: серия обнулена, по жизням — минус жизнь
    Bomb,  ///< щелчок по бомбе: конец замера
    Expired,  ///< обычная цель истекла: серия обнулена, по жизням — минус жизнь (D-14)
    Tracked,  ///< цель засчитана наведением
    FalseStart,  ///< замер на цвет: щелчок раньше смены цвета — промах
    Tone,  ///< замер на звук (D-85): тон сигнала подан
    Cue,  ///< 3D (D-86): признак перед выходом — тень и шаги со стороны pan
};

struct GameEvent {
    GameEventKind kind = GameEventKind::Hit;
    Vec2 position;             ///< щелчка; у Expired и Tracked — центр цели
    int color = 0;             ///< цвет цели: 0 — синий, 1 — красный
    int points = 0;            ///< очки за событие
    double accuracy = 0.0;     ///< точность попадания, 0…1
    Nanoseconds reaction = 0;  ///< реакция попадания (D-12)
    /// Чистая реакция попадания (D-75): без вычета, известного к щелчку.
    Nanoseconds net = 0;
    int combo = 0;  ///< серия после события
    int score = 0;  ///< счёт после события
    /// У признака 3D (D-86) — откуда шаги: −1 слева … +1 справа от взгляда.
    double pan = 0.0;
};

/// Почему замер кончился.
enum class EndReason : std::uint8_t {
    None,    ///< ещё идёт
    Lives,   ///< кончились жизни
    Time,    ///< кончилось время
    Bomb,    ///< щелчок по бомбе
    GaveUp,  ///< Esc — конец попытки (D-40)
    ToMenu,  ///< M — в меню
};

/// Промахи по клеткам поля для итога замера: [столбец][строка].
using MissHeatmap = std::array<std::array<int, kHeatmapRows>, kHeatmapCols>;

/// Итог замера — для рекордов, истории и достижений (D-38).
struct GameSummary {
    MeasureOptions options;
    Field field;             ///< поле замера (D-52): в набор не входит
    std::uint64_t seed = 0;  ///< начало генератора замера (D-39)
    int score = 0;
    int hits = 0;
    int shots = 0;
    int misses = 0;   ///< промахи щелчком и фальстарты
    int expired = 0;  ///< истёкшие обычные цели
    int tracked = 0;  ///< цели, засчитанные наведением
    int max_combo = 0;
    double accuracy = 0.0;            ///< попадания / выстрелы, %
    double avg_reaction_ms = 0.0;     ///< средняя реакция попаданий, мс
    double median_reaction_ms = 0.0;  ///< медиана реакции попаданий, мс
    /// Чистая реакция (D-75) — главное число: средняя и медиана, мс; без
    /// вычета — как измеренная.
    double avg_net_ms = 0.0;
    double median_net_ms = 0.0;
    int display_hits = 0;     ///< реакций с вычетом вывода кадра
    double display_ms = 0.0;  ///< средний вычет вывода кадра у них, мс
    double input_ms = 0.0;  ///< вычет опроса мыши у каждой реакции, мс
    /// Набор оборудования игрока и его поправка у каждой реакции, мс (D-89);
    /// без набора — пусто и 0.
    std::string hardware;
    double correction_ms = 0.0;
    double precision = 0.0;  ///< средняя точность попаданий, %
    int catch_trials = 0;  ///< пустых проб (D-83): сигнал так и не загорелся
    int catch_clicks = 0;  ///< щелчков в окне пустой пробы — тоже фальстарты
    int cue_false = 0;  ///< ложных подсказок (D-86): рамка была, сигнала нет
    int cue_false_clicks = 0;  ///< щелчков после ложной подсказки — фальстарты
    int choice_errors = 0;  ///< не той кнопкой по сигналу (D-84) — промахи
    /// Префайр (D-67): средний угол от прицела до головы противника в кадре
    /// его показа, градусы; показов не было или без префайра — 0.
    double aim_angle_deg = 0.0;
    /// Стрейф (D-103): средняя за заходы доля удержания прицела на
    /// противнике, %, и медиана возврата на него после разворота, мс;
    /// заходов или возвратов не было, без стрейфа — 0.
    double hold_pct = 0.0;
    double return_ms = 0.0;
    int duration_ms = 0;  ///< от начала до конца замера
    EndReason end = EndReason::None;
    std::vector<double> reactions_ms;  ///< все реакции замера, по порядку
    /// Чистые реакции попаданий по порядку, мс (D-75): итог составного
    /// сценария — медиана по всем замерам прохождения (D-97); в файлы не
    /// пишется.
    std::vector<double> net_ms;
};

/// Медиана; пусто — 0.
double median(std::vector<double> values);

/// Опции замера здоровья protocol (D-88): смена цвета окна, по времени.
[[nodiscard]] MeasureOptions health_options(HealthProtocol protocol);

/// У замера что-то вычтено (D-75, D-89); нет — он «без вычета».
[[nodiscard]] bool deducted(const GameSummary& summary);

class Game {
public:
    /// Замер с опциями options на поле field с момента start; первая цель —
    /// сразу, остальные — вразнобой, i-я через i/N жизни цели (D-56); первые
    /// цели — не бомбы; у замера на цвет — первая пауза.
    ///
    /// health — замер здоровья (D-88, D-96; опции — health_options): смена
    /// цвета всего поля без жизней, пауза протокола (health_rules) от
    /// ответа, фальстарт — новая пауза, 30 с без ответа — провал и новая
    /// пауза; время вышло посреди пробы — она доигрывается. Пробы —
    /// health_probes.
    Game(const MeasureOptions& options, Random& rng, Nanoseconds start, Field field = {},
         std::optional<HealthProtocol> health = std::nullopt);

    /// Щелчок кнопкой в точку окна в момент t. По цели — ЛКМ и ПКМ, у целей
    /// четырёх цветов — ещё кнопки 4 и 5 (D-55), у замера на цвет — ЛКМ, ПКМ
    /// и СКМ; наведение и законченный замер щелчков не принимают. raw —
    /// время щелчка из потока сырого ввода (D-24): у замера здоровья — в
    /// пробу.
    void click(MouseButton button, Vec2 point, Nanoseconds t, bool raw = false);

    /// Кадр на момент now: конец по времени, истечение цели, движение и
    /// наводка. cursor — курсор в окне (у 3D — взгляд); walk — клавиши хода,
    /// приседа и прыжка кадра у 3D (kWalkForward…, D-60, D-68).
    void update(Nanoseconds now, Vec2 cursor, std::uint8_t walk = 0);

    /// Кадр, нарисованный на момент frame_time, показан в presented_at (D-12).
    void frame_presented(Nanoseconds frame_time, Nanoseconds presented_at);
    /// Вычет опроса мыши у каждой реакции замера (D-75) — до первого щелчка.
    void set_input_delay(Nanoseconds delay) { input_delay_ = delay; }
    [[nodiscard]] Nanoseconds input_delay() const { return input_delay_; }
    /// Поправка набора оборудования hardware у каждой реакции (D-89) — сверх
    /// вычета D-75; до первого щелчка.
    void set_correction(std::string hardware, Nanoseconds correction);
    /// Кадр, показанный в display.presented_at, выведен на экран (D-75):
    /// true — в нём впервые показан стимул, вывод идёт в вычет его реакции.
    bool frame_displayed(const FrameDisplay& display);
    /// Замер на звук (D-85): к now пора подать тон сигнала.
    [[nodiscard]] bool tone_due(Nanoseconds now) const;
    /// Тон сигнала подан в поток в put_at: реакция — от подачи.
    void tone_played(Nanoseconds put_at);
    /// Тон, поданный в put_at, к динамику уходит не раньше out_at (D-85):
    /// вывод звука — в вычет, как вывод кадра; щелчок раньше — задним
    /// числом. true — тон этого замера.
    bool tone_output(Nanoseconds put_at, Nanoseconds out_at);

    /// Конец по слову игрока: Esc или M.
    void finish(EndReason why, Nanoseconds now);

    [[nodiscard]] bool over() const { return end_ != EndReason::None; }
    [[nodiscard]] EndReason end_reason() const { return end_; }
    [[nodiscard]] const MeasureOptions& options() const { return options_; }
    /// Поле замера в логических пикселях (D-52).
    [[nodiscard]] Field field() const { return rules_.field; }
    [[nodiscard]] bool screen_stimulus() const { return options_.stimulus == Stimulus::Screen; }
    /// Замер на звук (D-85): окно не меняется, сигнал — тон.
    [[nodiscard]] bool sound_stimulus() const { return options_.stimulus == Stimulus::Sound; }
    /// Сигнал после паузы — смена цвета или звук: пробы, фальстарты.
    [[nodiscard]] bool signal_stimulus() const { return is_signal(options_.stimulus); }
    /// 3D-выглядывание (D-58): «точка» щелчка и курсор кадра — взгляд
    /// (x — рыскание, y — тангаж, градусы).
    [[nodiscard]] bool peek_stimulus() const { return options_.stimulus == Stimulus::Peek; }
    /// 3D: противник — его выход и когда показан кадр, где он виден впервые;
    /// waiting — честного выхода с места игрока не нашлось, противник ждёт
    /// (Peek::idle) и пробует снова после новой паузы. Признаки (D-86): когда
    /// тень и шаги, выход, о котором они, ложный ли (тогда никто не выходит:
    /// peek — ожидание до конца окна) и прозвучал ли. Волна (D-103): снят
    /// или ушёл в этой волне — done; показ снятого остаётся до новой волны.
    struct Enemy3D {
        Peek peek;
        std::optional<Nanoseconds> shown;
        bool waiting = false;
        bool done = false;
        std::optional<Nanoseconds> cue_at;
        std::optional<Peek> cue_peek;
        bool false_cue = false;
        bool cue_sounded = false;
        /// Стрейф (D-103): сколько был на виду и под прицелом в этом заходе;
        /// прицел на нём в прошлом кадре; заход оценён; разворот, на котором
        /// прицел был на нём (ждём срыва), и разворот, после которого
        /// сорвался (ждём возврата); следующий разворот пути.
        Nanoseconds seen = 0;
        Nanoseconds held = 0;
        bool on = false;
        bool judged = false;
        std::optional<Nanoseconds> armed;
        std::optional<Nanoseconds> lost;
        std::size_t next_turn = 0;
    };
    /// Признак (D-86) у противника e в момент t: тень у края укрытия — от
    /// признака до показа, у ложного — до конца его окна.
    [[nodiscard]] bool cue_shown(const Enemy3D& e, Nanoseconds t) const;
    /// 3D: противники (до трёх, D-61); взгляд, место и тело игрока прошлого
    /// кадра (D-68).
    [[nodiscard]] const std::vector<Enemy3D>& enemies() const { return enemies_; }
    [[nodiscard]] View view() const { return view_; }
    [[nodiscard]] Spot spot() const { return spot_; }
    [[nodiscard]] Stance stance() const { return stance_; }
    /// Первая цель; все цели на поле — targets() (D-56).
    [[nodiscard]] const Target& target() const { return targets_.front(); }
    /// Цели на поле по порядку отрисовки: щелчок берёт верхнюю — последнюю.
    [[nodiscard]] const std::vector<Target>& targets() const { return targets_; }
    /// Ступень ускорения (D-57): попадания и засчитывания / kSpeedupHits; без
    /// ускорения — 0.
    [[nodiscard]] int speed_step() const;
    /// Замер на цвет: окно в момент t — уже другого цвета; в пустой пробе
    /// (D-83) и после ложной подсказки (D-86) — нет.
    [[nodiscard]] bool signal_lit(Nanoseconds t) const { return !no_signal() && t >= signal_at_; }
    /// Замер на цвет с подсказкой (D-86): рамка видна в момент t — от
    /// подсказки до сигнала, у ложной — до конца её окна.
    [[nodiscard]] bool cue_lit(Nanoseconds t) const;
    /// Пустых проб (D-83), до которых дошёл замер, и щелчков в них.
    [[nodiscard]] int catch_trials() const { return catch_trials_; }
    [[nodiscard]] int catch_clicks() const { return catch_clicks_; }
    /// Ложных подсказок (D-86), до которых дошёл замер, и щелчков после них.
    [[nodiscard]] int cue_false() const { return cue_false_; }
    [[nodiscard]] int cue_false_clicks() const { return cue_false_clicks_; }
    /// Префайр (D-67): средний угол наводки на голову в кадре показа;
    /// показов не было или без префайра — пусто.
    [[nodiscard]] std::optional<double> aim_angle() const;
    /// Стрейф (D-103): доля удержания прицела на противнике в этом заходе
    /// (до первого кадра на виду — в прошлом), 0…1; заходов не было — пусто.
    [[nodiscard]] std::optional<double> hold_now() const;
    /// Стрейф: средняя доля удержания за оценённые заходы, 0…1, и медиана
    /// возврата после разворота, мс; не было — пусто.
    [[nodiscard]] std::optional<double> hold_mean() const;
    [[nodiscard]] std::optional<double> return_median_ms() const;
    [[nodiscard]] bool strafe() const { return peek_stimulus() && options_.strafe != Strafe::None; }
    /// Выбор кнопки (D-84): цвет сигнала этой пробы (как у целей: 0 — ЛКМ,
    /// 1 — ПКМ, 2, 3 — кнопки 4 и 5) и ошибок выбора.
    [[nodiscard]] int signal_color() const { return signal_color_; }
    [[nodiscard]] int choice_errors() const { return choice_errors_; }

    [[nodiscard]] int score() const { return score_; }
    [[nodiscard]] int hits() const { return hits_; }
    [[nodiscard]] int shots() const { return shots_; }
    [[nodiscard]] int misses() const { return misses_; }
    [[nodiscard]] int expired() const { return expired_; }
    [[nodiscard]] int lives_left() const { return max_lives_ - lost_; }
    /// Окончание по времени: осталось на момент now.
    [[nodiscard]] Nanoseconds time_left(Nanoseconds now) const;
    [[nodiscard]] int combo() const { return combo_; }
    [[nodiscard]] int max_combo() const { return max_combo_; }
    /// Попадания / выстрелы, %; без выстрелов — 0.
    [[nodiscard]] double accuracy() const;
    /// Средняя реакция попаданий, мс; без попаданий — 0.
    [[nodiscard]] double avg_reaction_ms() const;
    /// Медиана реакции попаданий, мс; без попаданий — 0.
    [[nodiscard]] double median_reaction_ms() const;
    /// Средняя точность попаданий, %; без попаданий — 0.
    [[nodiscard]] double precision() const;
    /// Реакции замера, по порядку.
    [[nodiscard]] const std::vector<Nanoseconds>& reactions() const { return reactions_; }
    /// Чистые реакции (D-75), по порядку: измеренная минус вывод кадра, если
    /// он уже известен, и опрос мыши.
    [[nodiscard]] std::vector<Nanoseconds> net_reactions() const;
    /// Средняя и медиана чистой реакции, мс; без попаданий — 0.
    [[nodiscard]] double avg_net_ms() const;
    [[nodiscard]] double median_net_ms() const;
    [[nodiscard]] const MissHeatmap& miss_heatmap() const { return heatmap_; }

    /// События с прошлого вызова, по порядку.
    std::vector<GameEvent> take_events();

    [[nodiscard]] GameSummary summary() const;

    /// Замер здоровья (D-88): протокол; обычный замер — пусто.
    [[nodiscard]] std::optional<HealthProtocol> health() const { return health_; }
    /// Пробы замера здоровья по порядку, вычеты — какие известны сейчас:
    /// вывод кадра узнаётся позже щелчка (D-75).
    [[nodiscard]] std::vector<HealthProbe> health_probes() const;
    /// Что показать в паузе замера здоровья в момент now: первую секунду
    /// после ответа — его чистую реакцию, после фальстарта — «рано», после
    /// провала — «нет ответа» (kHealthFeedback); иначе — пусто.
    struct Feedback {
        ProbeKind kind = ProbeKind::Response;
        double net_ms = 0.0;
    };
    [[nodiscard]] std::optional<Feedback> health_feedback(Nanoseconds now) const;

private:
    /// Новая цель на месте цели slot.
    void respawn(std::size_t slot, Nanoseconds now);
    /// Правила новых целей: с ускорением — короче и быстрее (D-57).
    [[nodiscard]] TargetRules rules_now() const;
    /// Момент после случайной паузы 1–3 с от from: смена цвета и выход
    /// противника (kScreenMinDelay…kScreenMaxDelay).
    Nanoseconds after_pause(Nanoseconds from);
    void next_signal(Nanoseconds from);
    /// Проба без сигнала — пустая (D-83) или с ложной подсказкой (D-86) — к
    /// моменту t: дошёл до несостоявшегося сигнала (у ложной — до
    /// подсказки) — проба в счёт, кончилось её окно — новая проба.
    void advance_catch(Nanoseconds t);
    /// Сигнала в этой пробе не будет.
    [[nodiscard]] bool no_signal() const { return catch_ || false_cue_; }
    void lose_life(Nanoseconds at);
    void end(EndReason why, Nanoseconds at);
    void record_miss(Vec2 point);
    void click_screen(MouseButton button, Vec2 point, Nanoseconds t);
    void click_target(MouseButton button, Vec2 point, Nanoseconds t);
    void click_peek(MouseButton button, View view, Nanoseconds t);
    /// 3D: следующий выход противника slot — после паузы от from.
    void next_peek(std::size_t slot, Nanoseconds from);
    /// Волна (D-103): все противники выходят разом после паузы от from.
    void next_wave(Nanoseconds from);
    /// Противник slot ушёл, не взятый: как истёкшая цель (D-14).
    void enemy_expired(Nanoseconds now);
    /// Стрейф (D-103): удержание противника e в кадре от from до to — по
    /// взгляду кадра; заход кончился — оценка.
    void track_strafe(Enemy3D& e, Nanoseconds from, Nanoseconds to);
    /// Попадание в момент t по стимулу, показанному в shown со строками rows;
    /// chained — время от предыдущего попадания волны (D-103): щелчок к
    /// щелчку, вычета нет.
    void hit(Nanoseconds shown, Rows rows, Nanoseconds t, bool chained = false);
    /// В кадре presented_at впервые показан стимул: ждёт вывода (D-75).
    void note_shown(Nanoseconds presented_at);

    /// Попадание для вычета (D-75): кадр стимула, его строки, щелчок и вывод
    /// кадра у стимула, когда он известен.
    struct HitTiming {
        Nanoseconds presented = 0;
        Rows rows{};
        Nanoseconds click = 0;
        std::optional<Nanoseconds> display;
        bool chained = false;
    };
    [[nodiscard]] Nanoseconds net_of(const HitTiming& hit) const;

    // Замер здоровья (D-88): проба по порядку; у ответа — его попадание в
    // hit_timing_.
    struct HealthMark {
        ProbeKind kind = ProbeKind::Response;
        Nanoseconds signal = 0;  // абсолютное время показа сигнала
        Nanoseconds click = 0;  // абсолютное время щелчка или провала
        MouseButton button = MouseButton::Left;
        bool raw = false;
        std::size_t hit = 0;
    };
    /// Замер здоровья к моменту now: провал по таймауту, конец по времени.
    void update_health(Nanoseconds now);

    MeasureOptions options_;
    std::optional<HealthProtocol> health_;
    std::vector<HealthMark> health_marks_;
    Nanoseconds probe_done_ = 0;  // здоровье: когда решилась последняя проба
    bool raw_click_ = false;  // здоровье: время щелчка — из сырого ввода
    TargetRules rules_;
    int max_lives_;
    Random& rng_;
    std::vector<Target> targets_;
    int spawned_ = 0;
    // Замер на цвет: когда окно сменит цвет и когда это показано; у звука
    // — когда тон подан и когда выйдет (D-85).
    Nanoseconds signal_at_ = 0;
    std::optional<Nanoseconds> signal_shown_;
    std::optional<Nanoseconds> tone_out_;
    // Пустая проба (D-83), подсказка и ложная ли она (D-86); в счёт ли
    // проба без сигнала уже.
    bool catch_ = false;
    std::optional<Nanoseconds> cue_at_;
    bool false_cue_ = false;
    bool empty_counted_ = false;
    int catch_trials_ = 0;
    int catch_clicks_ = 0;
    int cue_false_ = 0;
    int cue_false_clicks_ = 0;
    // Выбор кнопки (D-84): цвет сигнала пробы и ошибок выбора.
    int signal_color_ = 0;
    int choice_errors_ = 0;
    int aim_shows_ = 0;  // префайр (D-67): показов с углом наводки
    // 3D (D-58, D-60, D-61, D-68): противники, взгляд, место и тело игрока.
    std::vector<Enemy3D> enemies_;
    std::optional<Nanoseconds> wave_kill_;  // волна (D-103): последнее попадание
    View view_;
    Spot spot_;
    Stance stance_;

    Nanoseconds start_;
    Nanoseconds ends_at_ = 0;  // окончание по времени
    Nanoseconds last_update_;
    Nanoseconds ended_at_ = 0;
    EndReason end_ = EndReason::None;

    int score_ = 0;
    int hits_ = 0;
    int shots_ = 0;
    int misses_ = 0;
    int expired_ = 0;
    int tracked_ = 0;
    int lost_ = 0;
    int combo_ = 0;
    int max_combo_ = 0;
    Nanoseconds total_reaction_ = 0;
    double precision_sum_ = 0.0;
    double aim_angle_sum_ = 0.0;  // префайр (D-67): сумма углов наводки у показов
    // Стрейф (D-103): доли удержания оценённых заходов и возвраты после
    // разворотов.
    std::vector<double> holds_;
    std::vector<Nanoseconds> returns_;
    std::vector<Nanoseconds> reactions_;
    // Вычет (D-75): опрос мыши, попадания, кадры со стимулом без вывода и
    // вывод последних из них.
    Nanoseconds input_delay_ = 0;
    // Набор оборудования и его поправка (D-89).
    std::string hardware_;
    Nanoseconds correction_ = 0;
    std::vector<HitTiming> hit_timing_;
    std::vector<Nanoseconds> shown_frames_;
    std::vector<FrameDisplay> displays_;
    MissHeatmap heatmap_{};
    std::vector<GameEvent> events_;
};

}  // namespace aim::core
