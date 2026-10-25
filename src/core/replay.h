#pragma once

// Реплей замера (D-39): записан вход, а не картинка — опции, начало
// генератора и вызовы Game по порядку: щелчки, кадры с курсором, показы
// кадров, их вывод на экран (D-75), конец по слову игрока; время — от
// начала замера. Логика замера
// детерминирована, так что тот же вход даёт тот же замер. Запись ведёт
// Flow (core/flow.h), проигрывает ReplayPlayer; текст файла — здесь, файлы
// — программа (app/player_files.h).

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/game.h"
#include "core/measure.h"
#include "core/mouse.h"
#include "core/random.h"
#include "core/runs.h"
#include "core/target.h"
#include "core/time.h"

namespace aim::core {

/// Какой вызов Game записан.
enum class ReplayStepKind : std::uint8_t {
    Click,      ///< Game::click
    Update,     ///< Game::update: кадр и курсор
    Shown,      ///< Game::frame_presented
    Finish,     ///< Game::finish: Esc или M
    Displayed,  ///< Game::frame_displayed (D-75): вывод — Replay::displays по порядку
    Tone,       ///< Game::tone_played (D-85): подача — time
    ToneOut,    ///< Game::tone_output (D-85): подача — time, вывод — until
};

/// Шаг записи. Время — наносекунды от начала замера; у щелчка, сделанного
/// до начала (сырой ввод раньше события SDL), — меньше нуля.
struct ReplayStep {
    ReplayStepKind kind = ReplayStepKind::Update;
    std::int64_t at = 0;  ///< кадр, в котором сделан вызов
    std::int64_t time = 0;  ///< щелчка, показа кадра или конца; у Update — как at
    Vec2 point;              ///< точка щелчка; у Update — курсор
    std::uint8_t walk = 0;   ///< у Update — клавиши хода 3D (D-60, D-68)
    std::int64_t until = 0;  ///< у ToneOut — вывод звука (D-85)
    MouseButton button = MouseButton::Left;
    EndReason reason = EndReason::None;

    friend bool operator==(const ReplayStep&, const ReplayStep&) = default;
};

/// Вывод кадра на экран в записи (D-75, FrameDisplay): времена — от начала
/// замера.
struct ReplayDisplay {
    std::int64_t presented = 0;
    std::int64_t out = 0;
    std::int64_t vblank = 0;
    std::int64_t period = 0;
    int total_rows = 0;
    int active_rows = 0;
    double row_offset = 0.0;
    double row_scale = 1.0;

    friend bool operator==(const ReplayDisplay&, const ReplayDisplay&) = default;
};

/// Реплей: замер (когда, опции, начало генератора, итог) и его вход; у
/// k-го шага Displayed — вывод displays[k].
struct Replay {
    RunRecord run;
    std::vector<ReplayStep> steps;
    std::vector<ReplayDisplay> displays;
};

/// Первая строка файла — версия формата; вторая и третья — заголовок и
/// строка замера, как в истории (core/runs.h); дальше — шаги. Версия 9 —
/// как 8, в строке замера — волна (D-103). Версия 8 —
/// как 7, в строке замера — признаки у 3D (D-86). Версия 7 —
/// шаги версии 6, в строке замера — префайр (D-67) и новые значения опций
/// 3D (D-66). Версия 6 — с
/// пустыми пробами и подсказкой в строке замера (D-83, D-86) и клавишами
/// приседа и прыжка в шаге кадра (D-68) и шагами тона (D-85), версия 5 — с
/// чистой реакцией и
/// вычетом в строке замера и шагами вывода кадра (D-75), версия 4 — с
/// опциями 3D в строке замера и клавишами хода в шаге кадра (D-60, D-61),
/// версия 3 — с числом целей и ускорением (D-56, D-57), версия 2 — с полем
/// замера (D-52); реплей версии 1 — на поле 800×600.
inline constexpr std::string_view kReplayVersionLine = "# DP AIM Trainer replay v9";
inline constexpr std::string_view kReplayVersionLineV8 = "# DP AIM Trainer replay v8";
inline constexpr std::string_view kReplayVersionLineV7 = "# DP AIM Trainer replay v7";
inline constexpr std::string_view kReplayVersionLineV6 = "# DP AIM Trainer replay v6";
inline constexpr std::string_view kReplayVersionLineV5 = "# DP AIM Trainer replay v5";
inline constexpr std::string_view kReplayVersionLineV4 = "# DP AIM Trainer replay v4";
inline constexpr std::string_view kReplayVersionLineV3 = "# DP AIM Trainer replay v3";
inline constexpr std::string_view kReplayVersionLineV2 = "# DP AIM Trainer replay v2";
inline constexpr std::string_view kReplayVersionLineV1 = "# DP AIM Trainer replay v1";

/// Папка реплеев в папке сохранений.
inline constexpr std::string_view kReplayFolder = "replays";

/// Имя файла реплея набора options у профиля: profileN_<ключ набора>.replay,
/// «;» ключа — «_».
std::string replay_file_name(int profile, const MeasureOptions& options);
/// Файл реплея профиля: profileN_….replay.
bool is_replay_file(std::string_view name);

/// Текст файла реплея.
std::string write_replay(const Replay& replay, std::string_view newline = "\n");
/// Реплей из текста; не тот формат или испорченная строка — пусто: реплей
/// с пропуском не повторит замер.
std::optional<Replay> read_replay(std::string_view text);

/// Запись входа замера: шаги — по ходу, итог — в конце.
class ReplayRecorder {
public:
    /// Замер с опциями options и началом генератора seed начался в start.
    ReplayRecorder(const MeasureOptions& options, std::uint64_t seed, Nanoseconds start);

    void click(MouseButton button, Vec2 point, Nanoseconds t, Nanoseconds frame);
    void update(Nanoseconds now, Vec2 cursor, std::uint8_t walk = 0);
    void shown(Nanoseconds frame_time, Nanoseconds presented_at);
    /// В кадре frame_time узнали вывод кадра display (D-75).
    void displayed(Nanoseconds frame_time, const FrameDisplay& display);
    /// В кадре frame_time подан тон сигнала в put_at (D-85).
    void tone(Nanoseconds frame_time, Nanoseconds put_at);
    /// В кадре frame_time узнали: тон put_at уходит к динамику не раньше
    /// out_at (D-85).
    void tone_output(Nanoseconds frame_time, Nanoseconds put_at, Nanoseconds out_at);
    void finish(EndReason why, Nanoseconds t, Nanoseconds frame);

    /// Замер окончен: реплей с итогом run.
    std::shared_ptr<const Replay> take(const RunRecord& run);

private:
    [[nodiscard]] std::int64_t offset(Nanoseconds t) const;

    std::shared_ptr<Replay> replay_;
    Nanoseconds start_;
};

/// Проигрывание: замер заново из записи в реальном времени.
class ReplayPlayer {
public:
    /// Замер записи, начатый в start на часах проигрывания; генератор — по
    /// началу из записи, поле и вычет опроса мыши — из записи (D-52, D-75).
    ReplayPlayer(std::shared_ptr<const Replay> replay, const RandomFactory& make_random,
                 Nanoseconds start);

    /// Сделать шаги, чей кадр наступил к now; ход замера — как при записи.
    void advance(Nanoseconds now);

    [[nodiscard]] const Replay& replay() const { return *replay_; }
    [[nodiscard]] const Game& game() const { return game_; }
    [[nodiscard]] Game& game() { return game_; }
    /// Все шаги сделаны.
    [[nodiscard]] bool done() const { return next_ >= replay_->steps.size(); }
    /// Курсор игрока в последнем сделанном кадре.
    [[nodiscard]] Vec2 cursor() const { return cursor_; }
    /// Последний сделанный кадр на часах проигрывания: на этот момент
    /// замер и рисуется — как его видел игрок.
    [[nodiscard]] Nanoseconds frame_time() const { return frame_time_; }

private:
    [[nodiscard]] Nanoseconds clock(std::int64_t offset) const;

    std::shared_ptr<const Replay> replay_;
    std::unique_ptr<Random> random_;  // раньше game_: замер держит ссылку
    Nanoseconds start_;
    Game game_;
    std::size_t next_ = 0;
    std::size_t next_display_ = 0;
    Vec2 cursor_;
    Nanoseconds frame_time_;
};

}  // namespace aim::core
