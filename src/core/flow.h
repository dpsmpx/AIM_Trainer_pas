#pragma once

// Экраны и переходы между ними (docs/ARCHITECTURE.md, §5):
//
//   меню ──старт──► отсчёт 3 с ──► замер ──жизни, время, бомба, Esc──► итог
//    ▲  ◄──── M ─────┘   ▲          │ R (без записи)     R, «Ещё раз» │
//    │                   └──────────┘──────────────────────────────────┘
//    └──── M (с записью) из замера; Space, M, «В меню» из итога
//
//   составной сценарий (D-97): итог этапа ──«Дальше», Space, Enter──►
//   отсчёт следующего этапа или повтора; после последнего — экран с
//   итогом сценария (ScenarioFinished): Space, M, «В меню» — меню, R и
//   «Ещё раз» — сценарий с первого этапа; так же R и «Ещё раз» у этапа
//
//   меню ──реплей набора──► реплей ──Esc, Space, M──► меню
//   итог ──«Реплей» нового рекорда──► реплей ──Esc, Space, M──► итог (D-46)
//
// Кнопки итога срабатывают через kResultButtonsDelay после его появления:
// щелчок, начатый в замере, их не нажимает (AUD-02); так же Space после 3D
// с ходьбой — там это прыжок (D-68).
//
// Паузы нет: замер идёт непрерывно (D-40). У каждого замера — свой
// генератор случайных чисел с записанным началом, а вход замера пишется:
// реплей проигрывает его заново (D-39, core/replay.h).
//
// Ввод — события по порядку их времени (щелчки со временем из D-24, клавиши).
// Событие достаётся экрану, активному в момент разбора; после смены экрана
// остальные события кадра отбрасываются: нажатие не переходит на следующий
// экран (AUD-02). Клавиши — события, а не флаги, гаснущие в конце кадра:
// нажатие во время кадра не теряется (AUD-16).

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/game.h"
#include "core/hardware.h"
#include "core/layout.h"
#include "core/measure.h"
#include "core/mouse.h"
#include "core/profile.h"
#include "core/random.h"
#include "core/replay.h"
#include "core/scenario_run.h"
#include "core/scenarios.h"
#include "core/sensor.h"
#include "core/shoot.h"
#include "core/target.h"
#include "core/time.h"

namespace aim::core {

/// Shoot — экран съёмки калибровки (D-89, core/shoot.h); Sensor — экран
/// замера второй мышью (D-89, core/sensor.h).
/// ScenarioOver — итог составного сценария (D-97).
enum class Screen : std::uint8_t {
    Menu,
    Countdown,
    Game,
    GameOver,
    Replay,
    Shoot,
    Sensor,
    ScenarioOver
};

/// Клавиши, которые читают экраны; остальные программа не передаёт.
enum class Key : std::uint8_t {
    Escape,
    Space,
    R,
    M,
    Up,
    Down,
    PageUp,
    PageDown,
    Enter,
    Backspace,  ///< поле имени сценария (D-65)
    Shortcut,  ///< Ctrl + буква правки (KeyInput::letter): «Конструктор» (D-110)
    // Окно «Код» «Конструктора» (D-111): движение и правка текста.
    Left,
    Right,
    Home,
    End,
    Delete,
    Tab,
};

struct ClickInput {
    MouseButton button = MouseButton::Left;
    Vec2 position;
    Nanoseconds time = 0;  ///< время нажатия (D-24)
    bool raw = false;      ///< время — из потока сырого ввода (D-24)
};

struct KeyInput {
    Key key = Key::Escape;
    Nanoseconds time = 0;
    /// У Shortcut: буква латиницы в нижнем регистре — по месту клавиши.
    char letter = 0;
    /// Зажаты ли Shift и Ctrl (окно «Код»: выделение, по словам).
    bool shift = false;
    bool ctrl = false;
};

/// Колёсико мыши: y > 0 — от себя (вверх).
struct WheelInput {
    float y = 0;
    Nanoseconds time = 0;
};

/// Набранный текст, UTF-8: имя сценария в редакторе (D-65). Клавиши —
/// и событиями KeyInput: экраны, которым текст не нужен, читают их.
struct TextInput {
    std::string text;
    Nanoseconds time = 0;
};

using Input = std::variant<ClickInput, KeyInput, WheelInput, TextInput>;

/// План замера (D-97): этапы сценария; простой — один этап с одним
/// вариантом без условия: замер, как прежде.
using RunPlan = std::vector<Stage>;

/// Меню: что делает щелчок или клавиша. Переходам нужно знать только,
/// начат ли замер и с каким планом.
class MenuInput {
public:
    MenuInput() = default;
    MenuInput(const MenuInput&) = delete;
    MenuInput& operator=(const MenuInput&) = delete;
    MenuInput(MenuInput&&) = delete;
    MenuInput& operator=(MenuInput&&) = delete;
    virtual ~MenuInput() = default;

    /// Щелчок в меню; план замера — если щелчок его запускает.
    virtual std::optional<RunPlan> click(const ClickInput& click) = 0;
    /// Клавиша в меню (Esc закрывает панели, стрелки листают справку).
    virtual void key(const KeyInput& key) = 0;
    /// Колёсико в меню (листает справку и списки).
    virtual void wheel(const WheelInput& wheel) = 0;
    /// Набранный текст: имя в редакторе сценария (D-65).
    virtual void text(const TextInput& text) = 0;
    /// Номер сценария (Scenario::id) начатого замера: его ступени
    /// «Усложнять» — в профиле (D-100); замер не сценария — пусто.
    [[nodiscard]] virtual std::optional<int> run_scenario() const { return std::nullopt; }
    /// Меню во всё окно — поле (D-52): «Конструктор» (D-110); иначе — 800×600.
    [[nodiscard]] virtual bool full_window() const { return false; }
};

/// Длительность отсчёта перед игрой.
inline constexpr Nanoseconds kCountdown = ms(3000);

struct ScreenChanged {
    Screen from = Screen::Menu;
    Screen to = Screen::Menu;
};
struct AchievementUnlocked {
    int id = 0;
};
/// Замер окончен и записан в профиль; файлы пишет программа
/// (app/player_files.h).
struct RunFinished {
    RunRecord record;
    bool new_best = false;  ///< лучший замер своего набора (D-38)
    std::shared_ptr<const Replay> replay;  ///< вход замера (D-39)
};
/// Замер на звук не начат: нет устройства вывода звука (D-85).
struct SoundMissing {};
/// Съёмка калибровки окончена (D-89): что видела программа у каждой
/// вспышки, мс (Shoot::visible_ms).
struct ShootFinished {
    std::vector<std::optional<double>> visible;
};
/// Замер второй мышью окончен (D-89): поправка монитора (Sensor::correction_ms)
/// и замечено смен из скольких.
struct SensorFinished {
    std::optional<double> correction;
    int seen = 0;
    int flips = 0;
};
/// Составной сценарий окончен (D-97): последний этап или последняя
/// попытка — и «Дальше». Брошенный (M, «В меню») — без него.
struct ScenarioFinished {
    RunPlan plan;
    std::vector<StageRun> runs;  ///< все замеры хода по порядку
    int stages_passed = 0;
    bool passed = false;
};
using FlowEvent = std::variant<ScreenChanged, GameEvent, AchievementUnlocked, RunFinished,
                               SoundMissing, ShootFinished, SensorFinished, ScenarioFinished>;

class Flow {
public:
    /// seeds — источник начал генераторов замеров; make_random — генератор
    /// замера по началу (тесты дают заданную последовательность). now —
    /// время записи замера (программа даёт местное время).
    Flow(Profile& profile, Random& seeds, MenuInput& menu,
         RandomFactory make_random = engine_random, std::function<LocalTime()> clock = {});

    /// Ввод кадра, по порядку времени. now — время кадра.
    void input(std::span<const Input> events, Nanoseconds now);
    /// Кадр на момент now: отсчёт, замер. cursor — курсор в окне (у 3D —
    /// взгляд); walk — клавиши хода у 3D (D-60).
    void update(Nanoseconds now, Vec2 cursor, std::uint8_t walk = 0);
    /// Кадр на момент frame_time показан в presented_at (D-12).
    void frame_presented(Nanoseconds frame_time, Nanoseconds presented_at);
    /// В кадре frame_time узнали, когда кадр display.presented_at выведен на
    /// экран (D-75): идёт в вычет замера и в его запись.
    void frame_displayed(Nanoseconds frame_time, const FrameDisplay& display);
    /// Вычет опроса мыши сейчас (D-75): замер берёт его при начале.
    void set_input_delay(Nanoseconds delay) { input_delay_ = delay; }
    /// Набор оборудования игрока (D-89): замер берёт его поправку при
    /// начале; нет — без поправки.
    void set_hardware(std::optional<HardwareSet> set) { hardware_ = std::move(set); }
    /// Есть устройство вывода звука: без него замер на звук не начинается
    /// (D-85).
    void set_sound_ready(bool ready) { sound_ready_ = ready; }
    /// Замер на звук: пора подать тон сигнала (D-85).
    [[nodiscard]] bool tone_due() const;
    /// Тон сигнала подан в put_at: идёт в замер и в его запись.
    void tone_played(Nanoseconds put_at);
    /// Тон put_at уходит к динамику не раньше out_at (D-85): идёт в вычет
    /// замера и в его запись.
    void tone_output(Nanoseconds put_at, Nanoseconds out_at);
    /// Из меню — реплей с момента now (D-39); не в меню — ничего.
    void start_replay(std::shared_ptr<const Replay> replay, Nanoseconds now);
    /// Из меню — экран съёмки калибровки (D-89): щелчок — вспышка, Esc или
    /// M — обратно в меню с ShootFinished; не в меню — ничего.
    void start_shoot();
    /// Экран съёмки сейчас; не он — пусто.
    [[nodiscard]] const Shoot* shoot() const { return shoot_ ? &*shoot_ : nullptr; }
    /// Из меню — экран замера второй мышью (D-89): мышь-датчик — по
    /// отчётам сырого ввода (sensor_reports), Пробел — смены полос, Esc или
    /// M — обратно в меню с SensorFinished; не в меню — ничего.
    void start_sensor();
    /// Отчёты сырого ввода мышей кадра — экрану замера второй мышью.
    void sensor_reports(std::span<const RawReport> reports);
    /// Экран замера второй мышью сейчас; не он — пусто.
    [[nodiscard]] const Sensor* sensor() const { return sensor_ ? &*sensor_ : nullptr; }
    /// Из меню — замер здоровья protocol (D-88, D-96): отсчёт, затем смена
    /// цвета всего поля по протоколу; survey — ответы опроса перед ним (опрос
    /// выключен или пропущен — пусто). Конец по времени, Esc или M — сразу в
    /// меню, сессия — take_health; R — заново, без записи.
    void start_health(HealthProtocol protocol, std::optional<HealthSurvey> survey, Nanoseconds now);
    /// Ключ оборудования и есть ли время щелчка из сырого ввода — замер
    /// здоровья берёт их при начале.
    void set_health_hardware(std::string key, bool raw_input);
    /// Окно потеряло фокус или сменило размер посреди замера здоровья (Q6).
    void health_disturbed(bool focus_lost, bool resized);
    /// Идёт замер здоровья: его отсчёт или он сам.
    [[nodiscard]] bool health_running() const { return health_.has_value(); }
    /// Сессия законченного замера здоровья — один раз; нет — пусто.
    [[nodiscard]] std::optional<HealthSession> take_health();
    /// Поле окна сейчас (D-52): замер берёт его при начале отсчёта.
    void set_field(Field field) { field_ = field; }
    [[nodiscard]] Field window_field() const { return field_; }
    /// Поле экрана: у отсчёта и замера — поле замера, у реплея — записанное;
    /// меню и итог — 800×600 (D-50), пусто; меню во всё окно — поле окна.
    [[nodiscard]] std::optional<Field> field() const;

    /// На итоге — кнопка «Реплей»: замер — новый рекорд набора, и его вход
    /// записан (D-46).
    [[nodiscard]] bool replay_offered() const;
    /// Когда показан итог: кнопки срабатывают через kResultButtonsDelay.
    [[nodiscard]] Nanoseconds result_shown_at() const { return result_shown_; }
    /// Куда выходит реплей: в меню или на итог (D-46).
    [[nodiscard]] Screen replay_back() const { return replay_back_; }

    [[nodiscard]] Screen screen() const { return screen_; }
    [[nodiscard]] const MeasureOptions& options() const { return options_; }
    /// Ход составного сценария (D-97) — на отсчёте, в замере, на итоге его
    /// этапа и на итоге сценария; простой сценарий и прочее — пусто.
    [[nodiscard]] const ScenarioRun* scenario() const;
    /// Замер — в игре, на итоге (итоги и тепловая карта) и в реплее; иначе
    /// нет.
    [[nodiscard]] const Game* game() const;
    /// Реплей — на его экране; иначе нет.
    [[nodiscard]] const ReplayPlayer* replay() const;
    /// Итог последнего записанного замера; нет — пусто.
    [[nodiscard]] const std::optional<RunFinished>& last_run() const { return last_run_; }
    /// Отсчёт: 3, 2, 1 на момент now; вне отсчёта — 0.
    [[nodiscard]] int countdown_value(Nanoseconds now) const;

    /// События с прошлого вызова, по порядку.
    std::vector<FlowEvent> take_events();

private:
    void go(Screen to);
    void start_countdown(Nanoseconds now);
    /// Замер по плану из меню (D-97): без звука замер со звуком не
    /// начинается (D-85).
    void start_plan(RunPlan plan);
    /// Сценарий профиля, которым идёт ход; не сценарий — nullptr.
    Scenario* plan_owner();
    /// Этап хода сейчас — отсчёт его варианта.
    void start_stage();
    /// Сценарий с первого этапа: R и «Ещё раз» у этапа и итога сценария.
    void restart_plan();
    /// «Дальше» на итоге этапа: следующий этап, повтор или конец сценария.
    void next_stage();
    void finish_run();
    /// Замер здоровья окончен: сессия — в take_health, экран — меню.
    void finish_health();
    /// Замер записан, итог показан с момента разбираемого кадра.
    void show_result();
    /// Реплей с момента now; по выходу — экран back.
    void play(std::shared_ptr<const Replay> replay, Nanoseconds now, Screen back);
    /// Щелчок на итоге: кнопки (D-46); false — экран сменился.
    bool click_result(const ClickInput& click);
    void pass_game_events();
    /// Событие экрану; false — экран сменился, остальной ввод кадра — в сторону.
    bool handle(const Input& event);
    bool handle_menu(const Input& event);
    bool handle_game(const Input& event);
    bool handle_result(const Input& event);
    /// Итог сценария (D-97): кнопки «Ещё раз», «В меню»; Space, M, R.
    bool handle_scenario_over(const Input& event);

    Profile& profile_;
    Random& seeds_;
    MenuInput& menu_;
    RandomFactory make_random_;
    std::function<LocalTime()> clock_;
    Nanoseconds now_ = 0;      // время разбираемого кадра
    bool sound_ready_ = true;  // есть устройство вывода звука (D-85)
    std::optional<HardwareSet> hardware_;  // набор оборудования (D-89)
    std::optional<Shoot> shoot_;           // экран съёмки калибровки (D-89)
    std::optional<Sensor> sensor_;         // экран замера второй мышью (D-89)
    bool finished_ = false;                // замер уже записан в профиль
    Screen screen_ = Screen::Menu;
    MeasureOptions options_;
    Nanoseconds countdown_started_ = 0;
    Field field_;                  // поле окна сейчас
    Nanoseconds input_delay_ = 0;  // вычет опроса мыши сейчас (D-75)
    Field run_field_;  // поле замера: окна при начале отсчёта
    Nanoseconds result_shown_ = 0;
    Screen replay_back_ = Screen::Menu;  // куда выходит реплей
    std::uint64_t seed_ = 0;
    std::unique_ptr<Random> run_random_;  // раньше game_: замер держит ссылку
    std::optional<Game> game_;
    std::optional<ReplayRecorder> recorder_;  // вход замера game_
    std::optional<ScenarioRun> plan_;         // ход сценария (D-97)
    std::optional<int> plan_scenario_;  // его номер: ступени — в профиль (D-100)
    std::optional<ReplayPlayer> player_;
    std::optional<RunFinished> last_run_;
    // Замер здоровья (D-88): протокол, опрос, начало, оборудование, помехи
    // окна и законченная сессия.
    std::optional<HealthProtocol> health_;
    std::optional<HealthSurvey> health_survey_;
    LocalTime health_when_;
    std::string health_key_;
    bool health_raw_ = false;
    bool health_focus_lost_ = false;
    bool health_resized_ = false;
    std::optional<HealthSession> health_done_;
    std::vector<FlowEvent> events_;
};

}  // namespace aim::core
