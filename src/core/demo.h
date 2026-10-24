#pragma once

// Показ замера (D-101): замер с опциями мастера играет бот — живой
// предпросмотр. Бот ведёт курсор к цели плавно, как рука, щёлкает её
// кнопкой, держит прицел у наведения, отвечает на сигнал и тон, в 3D
// наводится на голову противника и стреляет; бомбы и пустые пробы
// пропускает. Звука нет: тон «подан» без вывода. Замер кончился — через
// kDemoRestart новый; идёт дольше kDemoLength — тоже. Без окна: программа
// рисует game() уменьшенно.

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "core/game.h"
#include "core/measure.h"
#include "core/random.h"
#include "core/screen.h"
#include "core/target.h"
#include "core/time.h"

namespace aim::core {

inline constexpr Nanoseconds kDemoRestart = ms(1000);
inline constexpr Nanoseconds kDemoLength = ms(15'000);
/// Реакция бота: от показа цели или сигнала до щелчка — не меньше.
inline constexpr Nanoseconds kDemoReaction = ms(250);
/// Курсор догоняет цель за это время примерно на две трети пути.
inline constexpr Nanoseconds kDemoAim = ms(70);
/// Между щелчками бота — не меньше.
inline constexpr Nanoseconds kDemoClickGap = ms(150);

class Demo {
public:
    /// Показ замера options на поле field с момента start; seed — начало
    /// генератора: тот же seed и те же кадры — тот же показ.
    Demo(const MeasureOptions& options, std::uint64_t seed, Nanoseconds start, Field field = {});
    // Замер держит ссылку на генератор показа: показ не копируется и не
    // переносится.
    Demo(const Demo&) = delete;
    Demo& operator=(const Demo&) = delete;
    Demo(Demo&&) = delete;
    Demo& operator=(Demo&&) = delete;
    ~Demo() = default;

    /// Кадр на момент now: бот смотрит на замер, щёлкает, двигает курсор;
    /// замер кончился и пора — новый. События кадра — для эффектов.
    std::vector<GameEvent> update(Nanoseconds now);

    [[nodiscard]] const Game& game() const { return *game_; }
    [[nodiscard]] const MeasureOptions& options() const { return options_; }
    /// Курсор бота в поле; у 3D — взгляд (рыскание, тангаж).
    [[nodiscard]] Vec2 cursor() const { return cursor_; }
    /// Замеров начато — с первого.
    [[nodiscard]] int games() const { return games_; }

private:
    void restart(Nanoseconds now);
    /// Бот на кадр dt: курсор к цели и щелчки.
    void play(Nanoseconds now, Nanoseconds dt);
    void play_signal(Nanoseconds now);
    void play_flat(Nanoseconds now, double pull);
    void play_peek(Nanoseconds now, double pull);
    void click(MouseButton button, Nanoseconds now);

    MeasureOptions options_;
    Field field_;
    EngineRandom rng_;
    std::unique_ptr<Game> game_;
    Vec2 cursor_;
    Nanoseconds started_ = 0;
    Nanoseconds last_ = 0;
    Nanoseconds last_click_ = 0;
    std::optional<Nanoseconds> over_at_;
    std::optional<Nanoseconds> lit_at_;  // сигнал замечен в этот кадр
    int games_ = 0;
};

}  // namespace aim::core
