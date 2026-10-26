// Замер по опциям (D-37): цель, наведение, смена цвета окна; окончание по
// жизням и по времени; реакция от показанного кадра (D-12), серия (D-14),
// щелчок по своему времени (AUD-03).

#include "core/game.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <optional>
#include <vector>

#include "core/random.h"
#include "core/rounding.h"
#include "core/rules.h"
#include "scripted_random.h"

namespace aim::core {
namespace {

using testing::ScriptedRandom;

constexpr Nanoseconds kT0 = ms(5'000);
constexpr PresetSettings kDefaults{
    .target_size = 40, .lifetime_ms = 1000, .lives = 15, .ending = Ending::Lives};
// Наборы kPresets.
constexpr int kScreen = 0;
constexpr int kClassic = 1;
constexpr int kTwoButtons = 2;
constexpr int kTracking = 3;

MeasureOptions preset(int index, PresetSettings settings = kDefaults) {
    return preset_options(index, settings);
}

// Места целей по очереди: (200, 200) и (600, 400) — далеко друг от друга, так
// что каждая цель встаёт с первой попытки. unit() не задан — 0,5: масштаб 1
// (радиус 40), не бомба.
void alternate_spots(ScriptedRandom& rng, int count) {
    for (int i = 0; i < count; ++i)
        rng.ints(i % 2 == 0 ? std::initializer_list<int>{200, 200}
                            : std::initializer_list<int>{600, 400});
}

Vec2 center_of(const Game& g) {
    return g.target().center();
}

// Показать текущую цель: кадр на момент frame, показан через 1 мс.
void show(Game& g, Nanoseconds frame) {
    g.frame_presented(frame, frame + ms(1));
}

TEST(Game, HitScoresAndMeasuresReactionFromShownFrame) {
    ScriptedRandom rng;
    alternate_spots(rng, 4);
    Game g(preset(kClassic), rng, kT0);
    show(g, kT0 + ms(15));  // показан в kT0 + 16 мс
    g.click(MouseButton::Left, center_of(g), kT0 + ms(316));
    EXPECT_EQ(g.score(), 13);
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.shots(), 1);
    EXPECT_EQ(g.combo(), 1);
    EXPECT_DOUBLE_EQ(g.accuracy(), 100);
    EXPECT_DOUBLE_EQ(g.precision(), 100);
    EXPECT_DOUBLE_EQ(g.avg_reaction_ms(), 300);
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].kind, GameEventKind::Hit);
    EXPECT_EQ(events[0].points, 13);
    EXPECT_EQ(events[0].reaction, ms(300));
    // Новая цель — с момента попадания, в другом месте.
    EXPECT_EQ(g.target().spawned_at(), kT0 + ms(316));
    EXPECT_DOUBLE_EQ(center_of(g).x, 600);
    EXPECT_TRUE(g.take_events().empty());
}

TEST(Game, MissCostsLifeAndRecordsHeatmap) {
    ScriptedRandom rng;
    alternate_spots(rng, 2);
    Game g(preset(kClassic), rng, kT0);
    show(g, kT0 + ms(15));
    g.click(MouseButton::Left, {790, 10}, kT0 + ms(300));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.shots(), 1);
    EXPECT_EQ(g.lives_left(), 14);
    EXPECT_DOUBLE_EQ(g.accuracy(), 0);
    EXPECT_EQ(g.miss_heatmap()[kHeatmapCols - 1][0], 1);
    EXPECT_EQ(g.take_events().at(0).kind, GameEventKind::Miss);
    EXPECT_DOUBLE_EQ(center_of(g).x, 200) << "промах цель не меняет";
}

TEST(Game, ClickBeforeTargetShownIsMiss) {
    ScriptedRandom rng;
    alternate_spots(rng, 2);
    Game g(preset(kClassic), rng, kT0);
    g.click(MouseButton::Left, center_of(g), kT0 + ms(300));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.hits(), 0);
}

TEST(Game, RightButtonInClassicIsMiss) {
    ScriptedRandom rng;
    alternate_spots(rng, 2);
    Game g(preset(kClassic), rng, kT0);
    show(g, kT0 + ms(15));
    g.click(MouseButton::Right, center_of(g), kT0 + ms(300));
    EXPECT_EQ(g.misses(), 1);
}

TEST(Game, OtherButtonsAreNotShots) {
    ScriptedRandom rng;
    alternate_spots(rng, 2);
    Game g(preset(kClassic), rng, kT0);
    show(g, kT0 + ms(15));
    g.click(MouseButton::Middle, center_of(g), kT0 + ms(300));
    g.click(MouseButton::X1, center_of(g), kT0 + ms(310));
    EXPECT_EQ(g.shots(), 0);
    EXPECT_EQ(g.lives_left(), 15);
}

TEST(Game, ClickBeforeExpiryCountsEvenIfProcessedLate) {
    ScriptedRandom rng;
    alternate_spots(rng, 3);
    Game g(preset(kClassic), rng, kT0);
    show(g, kT0 + ms(15));
    // Щелчок за 10 мс до конца жизни разобран в кадре уже после неё (AUD-03):
    // цель ещё не сменена — щелчки идут до update, по своему времени.
    g.click(MouseButton::Left, center_of(g), kT0 + ms(990));
    EXPECT_EQ(g.hits(), 1);
    g.update(kT0 + ms(1010), {});
    EXPECT_EQ(g.lives_left(), 15) << "сбитая цель не истекает";
    // Тот же щелчок по краю: к 990 мс радиус 0,8 px — мимо.
    ScriptedRandom rng2;
    alternate_spots(rng2, 3);
    Game h(preset(kClassic), rng2, kT0);
    show(h, kT0 + ms(15));
    h.click(MouseButton::Left, {center_of(h).x + 5, center_of(h).y}, kT0 + ms(990));
    EXPECT_EQ(h.misses(), 1);
}

TEST(Game, ExpiredTargetCostsLifeAndBreaksCombo) {
    ScriptedRandom rng;
    alternate_spots(rng, 8);
    Game g(preset(kClassic), rng, kT0);
    Nanoseconds t = kT0;
    for (int i = 0; i < 3; ++i) {
        show(g, t + ms(15));
        g.click(MouseButton::Left, center_of(g), t + ms(400));
        t += ms(400);
    }
    ASSERT_EQ(g.combo(), 3);
    g.take_events();
    g.update(t + ms(999), {});
    EXPECT_EQ(g.lives_left(), 15);
    g.update(t + ms(1000), {});
    EXPECT_EQ(g.lives_left(), 14);
    EXPECT_EQ(g.combo(), 0) << "D-14: пропущенная цель обрывает серию";
    EXPECT_EQ(g.max_combo(), 3);
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].kind, GameEventKind::Expired);
    EXPECT_EQ(g.target().spawned_at(), t + ms(1000));
}

TEST(Game, FirstTargetIsNeverBombAndBombsExpireFreely) {
    ScriptedRandom rng;
    alternate_spots(rng, 3);
    rng.units({0.5});  // масштаб первой цели; бомбу для неё не спрашивают
    Game g(preset(kClassic), rng, kT0);
    EXPECT_FALSE(g.target().is_bomb());
    show(g, kT0 + ms(15));
    rng.units({0.5, 0.0});  // следующая цель: масштаб 1, бомба
    g.click(MouseButton::Left, center_of(g), kT0 + ms(300));
    ASSERT_TRUE(g.target().is_bomb());
    g.take_events();
    g.update(kT0 + ms(1300), {});
    EXPECT_EQ(g.lives_left(), 15) << "бомба, которую не тронули, гаснет без штрафа";
    EXPECT_EQ(g.combo(), 1) << "и серию не обрывает (D-14)";
    EXPECT_TRUE(g.take_events().empty());
}

TEST(Game, BombClickEndsRun) {
    ScriptedRandom rng;
    // Dual: место и цвет; вторая цель — красная бомба.
    rng.ints({200, 200, 0, 600, 400, 1});
    rng.units({0.5, 0.5, 0.0});
    Game g(preset(kTwoButtons), rng, kT0);
    show(g, kT0 + ms(15));
    g.click(MouseButton::Left, center_of(g), kT0 + ms(300));
    ASSERT_TRUE(g.target().is_bomb());
    show(g, kT0 + ms(320));
    g.click(MouseButton::Right, center_of(g), kT0 + ms(600));
    EXPECT_TRUE(g.over());
    EXPECT_EQ(g.end_reason(), EndReason::Bomb);
    EXPECT_EQ(g.shots(), 2);
    EXPECT_EQ(g.lives_left(), 15);
    const std::vector<GameEvent> events = g.take_events();
    EXPECT_EQ(events.back().kind, GameEventKind::Bomb);
    g.click(MouseButton::Left, center_of(g), kT0 + ms(700));
    EXPECT_EQ(g.shots(), 2) << "после конца щелчки не принимаются";
}

TEST(Game, ComboMultiplierFromFiveAndTen) {
    ScriptedRandom rng;
    alternate_spots(rng, 13);
    Game g(preset(kClassic), rng, kT0);
    Nanoseconds t = kT0;
    std::vector<int> points;
    for (int i = 0; i < 11; ++i) {
        show(g, t + ms(15));
        g.click(MouseButton::Left, center_of(g), t + ms(300));
        points.push_back(g.take_events().at(0).points);
        t += ms(300);
    }
    // Масштаб 1: 13 очков, ×1,5 = 19,5 → 20 (к чётному), ×2 = 26.
    EXPECT_EQ(points[3], 13);
    EXPECT_EQ(points[4], 20);
    EXPECT_EQ(points[8], 20);
    EXPECT_EQ(points[9], 26);
    EXPECT_EQ(points[10], 26);
    EXPECT_EQ(g.max_combo(), 11);
}

TEST(Game, RunEndsWhenLivesAreGone) {
    ScriptedRandom rng;
    alternate_spots(rng, 2);
    Game g(preset(kClassic,
                  {.target_size = 40, .lifetime_ms = 1000, .lives = 5, .ending = Ending::Lives}),
           rng, kT0);
    for (int i = 0; i < 4; ++i)
        g.click(MouseButton::Left, {5, 5}, kT0 + ms(100) + ms(static_cast<Nanoseconds>(i)));
    EXPECT_FALSE(g.over());
    g.click(MouseButton::Left, {5, 5}, kT0 + ms(200));
    EXPECT_TRUE(g.over());
    EXPECT_EQ(g.end_reason(), EndReason::Lives);
    EXPECT_EQ(g.lives_left(), 0);
}

TEST(Game, DualNeedsMatchingButton) {
    ScriptedRandom rng;
    rng.ints({200, 200, 1});  // красная
    Game g(preset(kTwoButtons), rng, kT0);
    show(g, kT0 + ms(15));
    g.click(MouseButton::Left, center_of(g), kT0 + ms(300));
    EXPECT_EQ(g.misses(), 1);
    g.click(MouseButton::Right, center_of(g), kT0 + ms(350));
    EXPECT_EQ(g.hits(), 1);
}

TEST(Game, SideButtonsShootOnlyWithFourColors) {
    // Кнопки 4 и 5 (D-55): у двух цветов — не выстрел, у четырёх — по своей
    // цели.
    ScriptedRandom two;
    two.ints({200, 200, 1});
    Game dual(preset(kTwoButtons), two, kT0);
    show(dual, kT0 + ms(15));
    dual.click(MouseButton::X1, center_of(dual), kT0 + ms(300));
    dual.click(MouseButton::X2, center_of(dual), kT0 + ms(310));
    EXPECT_EQ(dual.shots(), 0);

    ScriptedRandom four;
    four.ints({200, 200, 2, 600, 400, 3});  // зелёная, потом жёлтая
    MeasureOptions o = preset(kClassic);
    o.buttons = Buttons::Four;
    Game g(o, four, kT0);
    show(g, kT0 + ms(15));
    g.click(MouseButton::X2, center_of(g), kT0 + ms(300));
    EXPECT_EQ(g.misses(), 1) << "зелёная — кнопкой 4, не 5";
    g.click(MouseButton::X1, center_of(g), kT0 + ms(350));
    EXPECT_EQ(g.hits(), 1);
    show(g, kT0 + ms(370));
    g.click(MouseButton::X2, center_of(g), kT0 + ms(600));
    EXPECT_EQ(g.hits(), 2);
    EXPECT_EQ(g.shots(), 3);
}

TEST(Game, TrackingScoresByHoverWithoutShots) {
    ScriptedRandom rng;
    rng.ints({400, 300, 60});  // место и скорость 60 px/с; unit() 0,5 — масштаб 1, влево
    rng.units({0.5, 0.5});
    Game g(preset(kTracking), rng, kT0);
    g.click(MouseButton::Left, center_of(g), kT0 + ms(10));
    EXPECT_EQ(g.shots(), 0) << "при наведении щелчки не читаются";
    Nanoseconds t = kT0;
    for (int i = 0; i < 89; ++i) {
        t += ms(10);
        g.update(t, center_of(g));
    }
    EXPECT_EQ(g.score(), 0);
    rng.ints({200, 200, 60});
    t += ms(10);
    g.update(t, center_of(g));
    EXPECT_EQ(g.score(), 13);
    EXPECT_EQ(g.hits(), 0);
    EXPECT_EQ(g.combo(), 0);
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].kind, GameEventKind::Tracked);
    EXPECT_EQ(g.target().spawned_at(), t);
    EXPECT_EQ(g.summary().tracked, 1);
}

TEST(Game, TrackingTargetLivesTwoAndHalfSeconds) {
    ScriptedRandom rng;
    rng.ints({400, 300, 60, 200, 200, 60});
    Game g(preset(kTracking), rng, kT0);
    g.update(kT0 + ms(2499), {0, 0});
    EXPECT_EQ(g.lives_left(), 15);
    g.update(kT0 + ms(2500), {0, 0});
    EXPECT_EQ(g.lives_left(), 14);
}

TEST(Game, AllReactionsAreKeptInOrder) {
    ScriptedRandom rng;
    alternate_spots(rng, 62);
    Game g(preset(kClassic), rng, kT0);
    Nanoseconds t = kT0;
    for (int i = 0; i < 60; ++i) {
        show(g, t + ms(15));
        g.click(MouseButton::Left, center_of(g), t + ms(16) + ms(static_cast<Nanoseconds>(i)));
        t += ms(500);
    }
    ASSERT_EQ(g.reactions().size(), 60U);
    EXPECT_EQ(g.reactions().front(), ms(0));
    EXPECT_EQ(g.reactions().back(), ms(59));
    const GameSummary s = g.summary();
    EXPECT_EQ(s.reactions_ms.size(), 60U);
    EXPECT_DOUBLE_EQ(s.median_reaction_ms, 29.5);
}

TEST(Game, SummaryAndGiveUp) {
    ScriptedRandom rng;
    alternate_spots(rng, 3);
    Game g(preset(kClassic), rng, kT0);
    show(g, kT0 + ms(15));
    // На 500 мс радиус — пик, 40 px: 20 px от центра — точность 50 %.
    g.click(MouseButton::Left, {center_of(g).x + 20, center_of(g).y}, kT0 + ms(500));
    g.click(MouseButton::Left, {5, 5}, kT0 + ms(600));
    g.finish(EndReason::GaveUp, kT0 + ms(700));
    EXPECT_TRUE(g.over());
    const GameSummary s = g.summary();
    EXPECT_EQ(s.options, preset(kClassic));
    EXPECT_EQ(s.score, 13);
    EXPECT_EQ(s.hits, 1);
    EXPECT_EQ(s.shots, 2);
    EXPECT_EQ(s.misses, 1);
    EXPECT_EQ(s.max_combo, 1);
    EXPECT_DOUBLE_EQ(s.accuracy, 50);
    EXPECT_DOUBLE_EQ(s.avg_reaction_ms, 484);
    EXPECT_DOUBLE_EQ(s.precision, 50);
    EXPECT_DOUBLE_EQ(s.median_reaction_ms, 484);
    EXPECT_EQ(s.end, EndReason::GaveUp);
    EXPECT_EQ(s.duration_ms, 700);
}

TEST(Game, TimeEndingIgnoresLivesAndStopsAtDuration) {
    ScriptedRandom rng;
    alternate_spots(rng, 4);
    PresetSettings timed = kDefaults;
    timed.ending = Ending::Time;
    Game g(preset(kClassic, timed), rng, kT0);
    for (int i = 0; i < 20; ++i)
        g.click(MouseButton::Left, {5, 5}, kT0 + ms(100) + ms(static_cast<Nanoseconds>(i)));
    EXPECT_FALSE(g.over()) << "по времени промахи жизней не снимают";
    EXPECT_EQ(g.misses(), 20);
    EXPECT_EQ(g.time_left(kT0 + ms(10'000)), ms(50'000));
    g.update(kT0 + ms(59'999), {});
    EXPECT_FALSE(g.over());
    g.click(MouseButton::Left, {5, 5}, kT0 + ms(60'000));
    EXPECT_TRUE(g.over()) << "щелчок после конца времени в замер не идёт";
    EXPECT_EQ(g.misses(), 20);
    EXPECT_EQ(g.end_reason(), EndReason::Time);
    EXPECT_EQ(g.summary().duration_ms, 60'000);
}

TEST(Game, ScreenReactionFromShownSignal) {
    ScriptedRandom rng;
    rng.ints({1500, 2000});  // паузы до смены цвета
    Game g(preset(kScreen), rng, kT0);
    EXPECT_TRUE(g.screen_stimulus());
    EXPECT_FALSE(g.signal_lit(kT0 + ms(1499)));
    EXPECT_TRUE(g.signal_lit(kT0 + ms(1500)));
    g.frame_presented(kT0 + ms(1490), kT0 + ms(1491));  // ещё тёмное окно
    g.frame_presented(kT0 + ms(1504), kT0 + ms(1506));  // первый кадр с сигналом
    g.frame_presented(kT0 + ms(1520), kT0 + ms(1521));
    g.click(MouseButton::Middle, {10, 10}, kT0 + ms(1756));
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.reactions().back(), ms(250)) << "от показа, а не от смены в логике (D-12)";
    EXPECT_EQ(g.score(), 0);
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].kind, GameEventKind::Hit);
    EXPECT_FALSE(g.signal_lit(kT0 + ms(1757))) << "после реакции — новая пауза";
    EXPECT_TRUE(g.signal_lit(kT0 + ms(3756)));
}

// ---- Замер здоровья (D-88, D-96) ----

// Замер здоровья 3 мин с паузами pauses (мс) по порядку.
Game health_game(ScriptedRandom& rng, std::initializer_list<int> pauses) {
    rng.ints(pauses);
    return {health_options(HealthProtocol::Short), rng, kT0, {}, HealthProtocol::Short};
}

TEST(Game, HealthPausesAreOfTheProtocol) {
    ScriptedRandom rng;
    // ЗЗ-10: паузы 2–10 с — генератор проверяет границы.
    rng.ints({2000, 10000});
    const Game g(health_options(HealthProtocol::Long), rng, kT0, {}, HealthProtocol::Long);
    EXPECT_EQ(g.health(), HealthProtocol::Long);
    EXPECT_FALSE(g.signal_lit(kT0 + ms(1999)));
    EXPECT_TRUE(g.signal_lit(kT0 + ms(2000)));
    EXPECT_EQ(g.time_left(kT0), ms(600'000)) << "десять минут — протокол, не границы опций";
}

TEST(Game, HealthProbesWithDeductionsFalseStartsAndTimeouts) {
    ScriptedRandom rng;
    Game g = health_game(rng, {1500, 1000, 2000, 1000});
    g.set_input_delay(ms(1) / 2);
    g.set_correction("ПК", ms(3));
    g.frame_presented(kT0 + ms(1504), kT0 + ms(1506));
    g.click(MouseButton::Right, {10, 10}, kT0 + ms(1756), true);
    // Вывод кадра узнался после щелчка — вычет задним числом (D-75).
    EXPECT_TRUE(g.frame_displayed({.presented_at = kT0 + ms(1506), .out_at = kT0 + ms(1516)}));
    const std::optional<Game::Feedback> shown = g.health_feedback(kT0 + ms(2000));
    ASSERT_TRUE(shown.has_value());
    EXPECT_EQ(shown.value_or(Game::Feedback{}).kind, ProbeKind::Response);
    EXPECT_DOUBLE_EQ(shown.value_or(Game::Feedback{}).net_ms, 250.0 - 10.0 - 0.5 - 3.0);
    EXPECT_FALSE(g.health_feedback(kT0 + ms(2756))) << "реакция видна секунду";
    // Щелчок в паузе — фальстарт и новая пауза от него; жизней нет.
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(2000));
    EXPECT_FALSE(g.over());
    EXPECT_EQ(g.health_feedback(kT0 + ms(2100)).value_or(Game::Feedback{}).kind,
              ProbeKind::FalseStart);
    EXPECT_FALSE(g.signal_lit(kT0 + ms(3999)));
    EXPECT_TRUE(g.signal_lit(kT0 + ms(4000)));
    // Сигнал показан, ответа нет 30 с — провал, новая пауза от него.
    g.frame_presented(kT0 + ms(4000), kT0 + ms(4002));
    g.update(kT0 + ms(34'001), {});
    EXPECT_TRUE(g.signal_lit(kT0 + ms(34'001))) << "30 с — от показа";
    g.update(kT0 + ms(34'002), {});
    EXPECT_FALSE(g.signal_lit(kT0 + ms(34'002)));
    EXPECT_EQ(g.health_feedback(kT0 + ms(34'500)).value_or(Game::Feedback{}).kind,
              ProbeKind::Timeout);
    EXPECT_TRUE(g.signal_lit(kT0 + ms(35'002)));
    const std::vector<HealthProbe> p = g.health_probes();
    ASSERT_EQ(p.size(), 3U);
    EXPECT_EQ(p[0].kind, ProbeKind::Response);
    EXPECT_EQ(p[0].signal, ms(1506));
    EXPECT_EQ(p[0].click, ms(1756));
    EXPECT_DOUBLE_EQ(p[0].reaction_ms, 250.0);
    EXPECT_DOUBLE_EQ(p[0].display_ms, 10.0);
    EXPECT_DOUBLE_EQ(p[0].input_ms, 0.5);
    EXPECT_DOUBLE_EQ(p[0].correction_ms, 3.0);
    EXPECT_DOUBLE_EQ(p[0].net_ms, 236.5);
    EXPECT_EQ(p[0].button, MouseButton::Right);
    EXPECT_TRUE(p[0].raw);
    EXPECT_EQ(p[1].kind, ProbeKind::FalseStart);
    EXPECT_EQ(p[1].click, ms(2000));
    EXPECT_FALSE(p[1].raw);
    EXPECT_EQ(p[2].kind, ProbeKind::Timeout);
    EXPECT_EQ(p[2].signal, ms(4002));
    EXPECT_EQ(p[2].click, ms(34'002));
    EXPECT_DOUBLE_EQ(p[2].net_ms, 30'000.0);
}

TEST(Game, HealthEndsInAPauseButFinishesAStartedProbe) {
    // Паузы по 1 с, ответ через 250 мс после показа: 143-й ответ — на
    // 179,036 с, следующий сигнал — после конца: конец в паузе, ровно в 180 с.
    ScriptedRandom calm;
    Game a = health_game(calm, {});
    Nanoseconds t = kT0;
    for (int i = 0; i < 143; ++i) {
        const Nanoseconds lit = t + ms(1000);
        a.frame_presented(lit, lit + ms(2));
        t = lit + ms(252);
        a.click(MouseButton::Left, {1, 1}, t);
    }
    EXPECT_FALSE(a.over());
    a.update(kT0 + ms(180'000), {});
    EXPECT_TRUE(a.over());
    EXPECT_EQ(a.end_reason(), EndReason::Time);
    EXPECT_EQ(a.summary().duration_ms, 180'000);
    EXPECT_EQ(a.health_probes().size(), 143U);
    // Кадра с сигналом не было (окно свёрнуто) — провал по таймауту всё
    // равно, от смены в логике.
    ScriptedRandom hidden;
    Game h = health_game(hidden, {1500});
    h.update(kT0 + ms(31'500), {});
    ASSERT_EQ(h.health_probes().size(), 1U);
    EXPECT_EQ(h.health_probes().front().kind, ProbeKind::Timeout);
    EXPECT_EQ(h.health_probes().front().signal, ms(1500));
    // Ответы через 1,25 с: 144-й сигнал — на 179,75 с, до конца; ответ
    // после конца — ещё в замере.
    ScriptedRandom late;
    Game b = health_game(late, {});
    t = kT0;
    for (int i = 0; i < 143; ++i) {
        const Nanoseconds lit = t + ms(1000);
        b.frame_presented(lit, lit);
        t = lit + ms(250);
        b.click(MouseButton::Left, {1, 1}, t);
    }
    b.frame_presented(kT0 + ms(179'750), kT0 + ms(179'750));
    b.update(kT0 + ms(180'100), {});
    EXPECT_FALSE(b.over()) << "начатая проба доигрывается";
    b.click(MouseButton::Left, {1, 1}, kT0 + ms(180'200));
    EXPECT_TRUE(b.over());
    EXPECT_EQ(b.health_probes().size(), 144U);
    EXPECT_EQ(b.summary().duration_ms, 180'200);
}

TEST(Game, OrdinaryGameHasNoHealthProbes) {
    ScriptedRandom rng;
    rng.ints({1500});
    Game g(preset(kScreen), rng, kT0);
    g.frame_presented(kT0 + ms(1504), kT0 + ms(1506));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1756), true);
    EXPECT_FALSE(g.health());
    EXPECT_TRUE(g.health_probes().empty());
    EXPECT_FALSE(g.health_feedback(kT0 + ms(1800)));
}

// ---- Пустые пробы (D-83) ----

MeasureOptions with_catch() {
    MeasureOptions o = preset(kScreen);
    o.catch_trials = true;
    o.ending = Ending::Lives;
    o.lives = 5;
    return o;
}

TEST(GameCatch, EmptyTrialNeverLightsClickInItIsFalseStart) {
    ScriptedRandom rng;
    rng.ints({1500, 2000});  // паузы
    rng.units({0.05, 0.5});  // первая проба — пустая (< 10 %), вторая — нет
    Game g(with_catch(), rng, kT0);
    EXPECT_FALSE(g.signal_lit(kT0 + ms(1600))) << "сигнал пустой пробы не загорается";
    g.frame_presented(kT0 + ms(1600), kT0 + ms(1601));
    g.update(kT0 + ms(1600), {});
    EXPECT_EQ(g.catch_trials(), 1) << "дошёл до несостоявшегося сигнала — проба в счёт";
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1700));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.catch_clicks(), 1);
    EXPECT_EQ(g.lives_left(), 4) << "щелчок в пустой пробе — фальстарт";
    EXPECT_EQ(g.take_events().at(0).kind, GameEventKind::FalseStart);
    // После фальстарта — обычная проба.
    EXPECT_FALSE(g.signal_lit(kT0 + ms(3699)));
    EXPECT_TRUE(g.signal_lit(kT0 + ms(3700)));
    g.frame_presented(kT0 + ms(3700), kT0 + ms(3702));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(3952));
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.reactions().back(), ms(250));
    const GameSummary s = g.summary();
    EXPECT_EQ(s.catch_trials, 1);
    EXPECT_EQ(s.catch_clicks, 1);
}

TEST(GameCatch, WindowEndsThenNewTrialClickBeforeSignalIsPlainFalseStart) {
    ScriptedRandom rng;
    rng.ints({1500, 1000});
    rng.units({0.0, 0.9});
    Game g(with_catch(), rng, kT0);
    g.update(kT0 + ms(2999), {});
    EXPECT_FALSE(g.signal_lit(kT0 + ms(4000))) << "окно пустой пробы — 1,5 с";
    g.update(kT0 + ms(3000), {});
    EXPECT_FALSE(g.signal_lit(kT0 + ms(3999))) << "новая проба — с новой паузой от конца окна";
    EXPECT_TRUE(g.signal_lit(kT0 + ms(4000)));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(3500));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.catch_clicks(), 0) << "щелчок в паузе следующей пробы — просто фальстарт";
    EXPECT_EQ(g.catch_trials(), 1);
}

TEST(GameCatch, ClickAfterWindowBeforeUpdateBelongsToNextTrial) {
    // Щелчки кадра разбираются до update: окно, кончившееся раньше щелчка,
    // закрывается по времени щелчка.
    ScriptedRandom rng;
    rng.ints({1500, 1000});
    rng.units({0.0, 0.9});
    Game g(with_catch(), rng, kT0);
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(3100));
    EXPECT_EQ(g.catch_trials(), 1);
    EXPECT_EQ(g.catch_clicks(), 0);
    EXPECT_EQ(g.misses(), 1);
}

// Считает обращения к генератору: шаги «пустая ли» (D-83) и «когда и
// ложная ли подсказка» (D-86) — только с опцией.
class CountingRandom final : public Random {
public:
    double unit() override {
        ++units;
        return 0.5;
    }
    int between(int lo, int /*hi*/) override {
        ++betweens;
        return lo;
    }
    int units = 0;
    int betweens = 0;
};

TEST(GameCatch, WithoutOptionRandomStepsAreTheSame) {
    // Без опции генератор идёт прежними шагами: прежние реплеи повторяются.
    for (const bool with : {false, true}) {
        CountingRandom rng;
        MeasureOptions o = with_catch();
        o.catch_trials = with;
        Game g(o, rng, kT0);
        g.frame_presented(kT0 + ms(1000), kT0 + ms(1001));
        g.click(MouseButton::Left, {10, 10}, kT0 + ms(1300));
        EXPECT_EQ(g.hits(), 1);
        EXPECT_EQ(rng.units, with ? 2 : 0) << (with ? "с опцией" : "без опции");
    }
}

TEST(GameCatch, AboutOneTrialInTen) {
    // Доля пустых проб — 10 %: на 2000 пробах с заданным началом — 8–12 %.
    EngineRandom rng(20261019);
    MeasureOptions o = with_catch();
    o.lives = kMaxLives;
    Game g(o, rng, kT0);
    Nanoseconds t = kT0;
    int trials = 0;
    while (trials < 2000 && !g.over()) {
        t += ms(10);
        g.update(t, {});
        g.frame_presented(t, t);
        if (g.signal_lit(t)) {
            g.click(MouseButton::Left, {10, 10}, t + ms(200));
            t += ms(200);
        }
        trials = g.hits() + g.catch_trials();
    }
    EXPECT_FALSE(g.over());
    EXPECT_EQ(g.misses(), 0);
    EXPECT_GE(g.catch_trials(), 160);
    EXPECT_LE(g.catch_trials(), 240);
}

// ---- Подсказка перед сменой цвета (D-86) ----

MeasureOptions with_cue() {
    MeasureOptions o = preset(kScreen);
    o.cue = true;
    o.ending = Ending::Lives;
    o.lives = 5;
    return o;
}

TEST(GameCue, FrameBeforeSignalReactionFromSignal) {
    ScriptedRandom rng;
    rng.ints({2000, 700});  // пауза, подсказка за 0,7 с до сигнала
    rng.units({0.5});       // подсказка настоящая
    Game g(with_cue(), rng, kT0);
    EXPECT_FALSE(g.cue_lit(kT0 + ms(1299)));
    EXPECT_TRUE(g.cue_lit(kT0 + ms(1300)));
    EXPECT_FALSE(g.signal_lit(kT0 + ms(1999)));
    EXPECT_TRUE(g.signal_lit(kT0 + ms(2000)));
    EXPECT_FALSE(g.cue_lit(kT0 + ms(2000))) << "с сигналом рамка гаснет";
    g.frame_presented(kT0 + ms(2000), kT0 + ms(2002));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(2252));
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.reactions().back(), ms(250)) << "реакция — от показа сигнала, не подсказки";
    EXPECT_EQ(g.cue_false(), 0);
    EXPECT_EQ(g.misses(), 0);
}

TEST(GameCue, FalseCueHasNoSignalClickAfterItIsFalseStart) {
    ScriptedRandom rng;
    rng.ints({2000, 600, 1500, 800});
    rng.units({0.1, 0.9});  // первая подсказка ложная (< 20 %), вторая — нет
    Game g(with_cue(), rng, kT0);
    g.update(kT0 + ms(1399), {});
    EXPECT_EQ(g.cue_false(), 0);
    g.update(kT0 + ms(1400), {});
    EXPECT_TRUE(g.cue_lit(kT0 + ms(1400)));
    EXPECT_EQ(g.cue_false(), 1) << "ложная — в счёте с показа";
    EXPECT_FALSE(g.signal_lit(kT0 + ms(2500))) << "за ложной подсказкой сигнала нет";
    EXPECT_TRUE(g.cue_lit(kT0 + ms(2500))) << "рамка — до конца окна";
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(2600));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.cue_false_clicks(), 1);
    EXPECT_EQ(g.lives_left(), 4) << "щелчок после ложной — фальстарт";
    EXPECT_EQ(g.take_events().at(0).kind, GameEventKind::FalseStart);
    // После фальстарта — новая проба: рамка погасла, подсказка настоящая.
    EXPECT_FALSE(g.cue_lit(kT0 + ms(2700)));
    EXPECT_TRUE(g.cue_lit(kT0 + ms(3300)));
    EXPECT_TRUE(g.signal_lit(kT0 + ms(4100)));
    const GameSummary s = g.summary();
    EXPECT_EQ(s.cue_false, 1);
    EXPECT_EQ(s.cue_false_clicks, 1);
}

TEST(GameCue, FalseCueWindowEndsThenNewTrial) {
    // Окно ложной подсказки — до несостоявшегося сигнала и ещё kCatchWindow.
    ScriptedRandom rng;
    rng.ints({2000, 600, 1000, 500});
    rng.units({0.0, 0.9});
    Game g(with_cue(), rng, kT0);
    g.update(kT0 + ms(3499), {});
    EXPECT_TRUE(g.cue_lit(kT0 + ms(3499)));
    g.update(kT0 + ms(3500), {});
    EXPECT_FALSE(g.cue_lit(kT0 + ms(3500)));
    EXPECT_TRUE(g.cue_lit(kT0 + ms(4000))) << "новая проба — с новой паузой от конца окна";
    EXPECT_TRUE(g.signal_lit(kT0 + ms(4500)));
    EXPECT_EQ(g.cue_false(), 1);
    EXPECT_EQ(g.cue_false_clicks(), 0);
    EXPECT_EQ(g.misses(), 0);
}

TEST(GameCue, ClickBeforeCueIsPlainFalseStart) {
    ScriptedRandom rng;
    rng.ints({2000, 600});
    rng.units({0.0});
    Game g(with_cue(), rng, kT0);
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1000));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.cue_false(), 0) << "до ложной подсказки не дошёл";
    EXPECT_EQ(g.cue_false_clicks(), 0);
}

TEST(GameCue, EmptyTrialHasNoCue) {
    ScriptedRandom rng;
    rng.ints({2000});
    rng.units({0.05});  // пустая проба (D-83)
    MeasureOptions o = with_cue();
    o.catch_trials = true;
    Game g(o, rng, kT0);
    for (const unsigned at : {0U, 1000U, 1500U, 2000U, 3000U})
        EXPECT_FALSE(g.cue_lit(kT0 + ms(at))) << at;
    g.update(kT0 + ms(2000), {});
    EXPECT_EQ(g.catch_trials(), 1);
    EXPECT_EQ(g.cue_false(), 0);
}

TEST(GameCue, WithoutOptionRandomStepsAreTheSame) {
    // Без опции генератор идёт прежними шагами: прежние реплеи повторяются.
    for (const bool with : {false, true}) {
        CountingRandom rng;
        MeasureOptions o = with_cue();
        o.cue = with;
        Game g(o, rng, kT0);
        g.frame_presented(kT0 + ms(1000), kT0 + ms(1001));
        g.click(MouseButton::Left, {10, 10}, kT0 + ms(1300));
        EXPECT_EQ(g.hits(), 1);
        EXPECT_EQ(rng.units, with ? 2 : 0) << (with ? "с опцией" : "без опции");
        EXPECT_EQ(rng.betweens, with ? 4 : 2) << (with ? "с опцией" : "без опции");
    }
}

TEST(GameCue, AboutOneFalseCueInFive) {
    // Доля ложных подсказок — 20 %: на 2000 пробах с заданным началом —
    // 17–23 %.
    EngineRandom rng(20261019);
    MeasureOptions o = with_cue();
    o.lives = kMaxLives;
    Game g(o, rng, kT0);
    Nanoseconds t = kT0;
    int trials = 0;
    while (trials < 2000 && !g.over()) {
        t += ms(10);
        g.update(t, {});
        g.frame_presented(t, t);
        if (g.signal_lit(t)) {
            g.click(MouseButton::Left, {10, 10}, t + ms(200));
            t += ms(200);
        }
        trials = g.hits() + g.cue_false();
    }
    EXPECT_FALSE(g.over());
    EXPECT_EQ(g.misses(), 0);
    EXPECT_GE(g.cue_false(), 340);
    EXPECT_LE(g.cue_false(), 460);
}

// ---- Реакция выбора (D-84) ----

MeasureOptions with_choice(Buttons b) {
    MeasureOptions o = preset(kScreen);
    o.choice = b;
    o.ending = Ending::Lives;
    o.lives = 5;
    return o;
}

TEST(GameChoice, SignalColorChoosesTheButton) {
    ScriptedRandom rng;
    rng.ints({1500, 1});  // пауза, цвет — красный: ПКМ
    Game g(with_choice(Buttons::Two), rng, kT0);
    EXPECT_EQ(g.signal_color(), 1);
    g.frame_presented(kT0 + ms(1500), kT0 + ms(1502));
    g.click(MouseButton::Right, {10, 10}, kT0 + ms(1802));
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.reactions().back(), ms(300));
    EXPECT_EQ(g.choice_errors(), 0);
}

TEST(GameChoice, WrongButtonIsChoiceErrorMiddleIsNoShot) {
    ScriptedRandom rng;
    rng.ints({1500, 0, 2000, 1});  // синий: ЛКМ; затем красный
    Game g(with_choice(Buttons::Two), rng, kT0);
    g.frame_presented(kT0 + ms(1500), kT0 + ms(1502));
    g.click(MouseButton::Middle, {10, 10}, kT0 + ms(1700));
    EXPECT_EQ(g.shots(), 0) << "средняя у выбора — не выстрел";
    g.click(MouseButton::Right, {10, 10}, kT0 + ms(1800));
    EXPECT_EQ(g.hits(), 0);
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.choice_errors(), 1);
    EXPECT_EQ(g.lives_left(), 4) << "не та кнопка — минус жизнь";
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].kind, GameEventKind::Miss);
    EXPECT_EQ(events[0].color, 0);
    // Новая пауза — и новый цвет.
    EXPECT_FALSE(g.signal_lit(kT0 + ms(3799)));
    EXPECT_TRUE(g.signal_lit(kT0 + ms(3800)));
    EXPECT_EQ(g.signal_color(), 1);
    // До сигнала — фальстарт, а не ошибка выбора.
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(3000));
    EXPECT_EQ(g.misses(), 2);
    EXPECT_EQ(g.choice_errors(), 1);
    EXPECT_EQ(g.summary().choice_errors, 1);
}

TEST(GameChoice, SideButtonsOnlyWithFourColors) {
    ScriptedRandom rng;
    rng.ints({1500, 2, 1500, 3});  // зелёный: кнопка 4; затем жёлтый
    Game four(with_choice(Buttons::Four), rng, kT0);
    four.frame_presented(kT0 + ms(1500), kT0 + ms(1502));
    four.click(MouseButton::X1, {10, 10}, kT0 + ms(1752));
    EXPECT_EQ(four.hits(), 1);
    EXPECT_EQ(four.signal_color(), 3);
    ScriptedRandom two_rng;
    two_rng.ints({1500, 0});
    Game two(with_choice(Buttons::Two), two_rng, kT0);
    two.frame_presented(kT0 + ms(1500), kT0 + ms(1502));
    two.click(MouseButton::X1, {10, 10}, kT0 + ms(1752));
    EXPECT_EQ(two.shots(), 0) << "кнопка 4 у двух цветов — не выстрел";
}

TEST(GameChoice, WithoutOptionRandomStepsAreTheSame) {
    // Без выбора генератор идёт прежними шагами: прежние реплеи повторяются;
    // любой кнопкой — по-прежнему ЛКМ, ПКМ и средней.
    for (const bool with : {false, true}) {
        CountingRandom rng;
        Game g(with_choice(with ? Buttons::Two : Buttons::Left), rng, kT0);
        g.frame_presented(kT0 + ms(1000), kT0 + ms(1001));
        g.click(MouseButton::Left, {10, 10}, kT0 + ms(1300));
        EXPECT_EQ(g.hits(), 1);
        EXPECT_EQ(rng.betweens, with ? 4 : 2) << (with ? "с опцией" : "без опции");
    }
    ScriptedRandom rng;
    Game any(with_choice(Buttons::Left), rng, kT0);
    any.frame_presented(kT0 + ms(1000), kT0 + ms(1001));
    any.click(MouseButton::Middle, {10, 10}, kT0 + ms(1300));
    EXPECT_EQ(any.hits(), 1);
}

// ---- Замер на звук (D-85) ----

constexpr int kSound = 7;

MeasureOptions with_sound() {
    MeasureOptions o = preset(kSound);
    o.ending = Ending::Lives;
    o.lives = 5;
    return o;
}

TEST(GameSound, ToneAfterPauseReactionFromPutOutputDeducted) {
    ScriptedRandom rng;
    rng.ints({1500});
    Game g(with_sound(), rng, kT0);
    EXPECT_TRUE(g.sound_stimulus());
    EXPECT_FALSE(g.tone_due(kT0 + ms(1499)));
    EXPECT_TRUE(g.tone_due(kT0 + ms(1500)));
    g.frame_presented(kT0 + ms(1500), kT0 + ms(1502));
    EXPECT_TRUE(g.tone_due(kT0 + ms(1502))) << "кадр звука не подаёт";
    g.tone_played(kT0 + ms(1503));
    EXPECT_FALSE(g.tone_due(kT0 + ms(1504)));
    EXPECT_EQ(g.take_events().at(0).kind, GameEventKind::Tone);
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1753));
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.reactions().back(), ms(250)) << "от подачи тона";
    // Забор тона узнан после щелчка — вычет задним числом.
    EXPECT_TRUE(g.tone_output(kT0 + ms(1503), kT0 + ms(1515)));
    EXPECT_EQ(g.net_reactions().back(), ms(238));
    const GameSummary s = g.summary();
    EXPECT_EQ(s.display_hits, 1);
    EXPECT_DOUBLE_EQ(s.display_ms, 12.0);
    EXPECT_FALSE(g.tone_output(kT0 + ms(1600), kT0 + ms(1610))) << "чужой тон";
}

TEST(GameSound, OutputBeforeClickAndFalseStartBeforeTone) {
    ScriptedRandom rng;
    rng.ints({1500, 2000});
    Game g(with_sound(), rng, kT0);
    // Пора, но тон ещё не подан — щелчок раньше сигнала: фальстарт.
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1501));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.take_events().at(0).kind, GameEventKind::FalseStart);
    EXPECT_FALSE(g.tone_due(kT0 + ms(3500)));
    EXPECT_TRUE(g.tone_due(kT0 + ms(3501)));
    g.tone_played(kT0 + ms(3501));
    EXPECT_TRUE(g.tone_output(kT0 + ms(3501), kT0 + ms(3511)));
    g.click(MouseButton::Right, {10, 10}, kT0 + ms(3801));
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.net_reactions().back(), ms(290));
}

// ---- Вычет задержек оборудования (D-75) ----

TEST(GameNet, ScreenNetIsMeasuredMinusDisplayAndPolling) {
    ScriptedRandom rng;
    rng.ints({1500, 2000});
    Game g(preset(kScreen), rng, kT0);
    g.set_input_delay(polling_delay(ms(1)));
    g.frame_presented(kT0 + ms(1490), kT0 + ms(1491));
    EXPECT_FALSE(g.frame_displayed({.presented_at = kT0 + ms(1491), .out_at = kT0 + ms(1495)}))
        << "в кадре без стимула вывод не нужен";
    g.frame_presented(kT0 + ms(1504), kT0 + ms(1506));
    // Кадр со сменой цвета вышел на экран через 8 мс; развёртка неизвестна.
    EXPECT_TRUE(g.frame_displayed({.presented_at = kT0 + ms(1506), .out_at = kT0 + ms(1514)}));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1706));
    EXPECT_EQ(g.reactions().back(), ms(200)) << "измеренная — как в D-12";
    ASSERT_EQ(g.net_reactions().size(), 1U);
    EXPECT_EQ(g.net_reactions().back(), ms(200) - ms(8) - 500'000);
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events[0].net, ms(200) - ms(8) - 500'000);
    const GameSummary s = g.summary();
    EXPECT_DOUBLE_EQ(s.median_reaction_ms, 200);
    EXPECT_DOUBLE_EQ(s.median_net_ms, 191.5);
    EXPECT_DOUBLE_EQ(s.avg_net_ms, 191.5);
    EXPECT_EQ(s.display_hits, 1);
    EXPECT_DOUBLE_EQ(s.display_ms, 8);
    EXPECT_DOUBLE_EQ(s.input_ms, 0.5);
    EXPECT_TRUE(deducted(s));
}

TEST(GameNet, WithoutDisplayOnlyPollingAndWithoutBothNothing) {
    ScriptedRandom rng;
    rng.ints({1500, 2000});
    Game g(preset(kScreen), rng, kT0);
    g.frame_presented(kT0 + ms(1504), kT0 + ms(1506));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1706));
    const GameSummary s = g.summary();
    EXPECT_DOUBLE_EQ(s.median_net_ms, 200) << "вычитать нечего — чистая как измеренная";
    EXPECT_EQ(s.display_hits, 0);
    EXPECT_FALSE(deducted(s));
}

TEST(GameNet, DisplayAfterClickIsDeductedLater) {
    // Щелчок раньше, чем узнали вывод кадра (угадал момент), — вычет задним
    // числом: в событии его ещё нет, в итоге — есть.
    ScriptedRandom rng;
    rng.ints({1500, 2000});
    Game g(preset(kScreen), rng, kT0);
    g.frame_presented(kT0 + ms(1504), kT0 + ms(1506));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1520));
    EXPECT_EQ(g.take_events().at(0).net, ms(14));
    EXPECT_TRUE(g.frame_displayed({.presented_at = kT0 + ms(1506), .out_at = kT0 + ms(1510)}));
    EXPECT_DOUBLE_EQ(g.summary().median_net_ms, 10);
    // Вывод позже щелчка — чистая ноль, а не «минус».
    Game late(preset(kScreen), rng, kT0);
    late.frame_presented(kT0 + ms(1504), kT0 + ms(1506));
    late.click(MouseButton::Left, {10, 10}, kT0 + ms(1508));
    late.frame_displayed({.presented_at = kT0 + ms(1506), .out_at = kT0 + ms(1520)});
    EXPECT_DOUBLE_EQ(late.summary().median_net_ms, 0);
}

TEST(GameNet, TargetLightsWhenScanReachesItsRows) {
    ScriptedRandom rng;
    alternate_spots(rng, 4);
    Game g(preset(kClassic), rng, kT0);
    show(g, kT0 + ms(15));  // показан в kT0 + 16 мс; круг — строки 160…240
    const Target& t = g.target();
    EXPECT_DOUBLE_EQ(t.shown_rows().top, t.center().y - t.drawn_radius(kT0 + ms(15)));
    EXPECT_DOUBLE_EQ(t.shown_rows().bottom, t.center().y + t.drawn_radius(kT0 + ms(15)));
    // Кадр выведен на обновлении в kT0 + 20 мс; 100 Гц, 1000 строк — строка
    // за 10 мкс; поле — с 40-й строки экрана.
    const FrameDisplay d{
        .presented_at = kT0 + ms(16),
        .out_at = kT0 + ms(20),
        .scan = {.vblank = kT0 + ms(20), .period = ms(10), .total_rows = 1000, .active_rows = 960},
        .row_offset = 40.0,
        .row_scale = 1.0};
    ASSERT_TRUE(g.frame_displayed(d));
    const Rows rows = t.shown_rows();
    g.click(MouseButton::Left, center_of(g), kT0 + ms(316));
    const Nanoseconds lit = kT0 + ms(20) + static_cast<Nanoseconds>((40.0 + rows.top) * 10'000);
    EXPECT_EQ(g.net_reactions().back(), kT0 + ms(316) - lit);
    EXPECT_EQ(display_delay(d, rows), lit - (kT0 + ms(16)));
}

TEST(GameTargets, StaggeredStartAndClickTakesTopTarget) {
    // Три цели (D-56): вразнобой через треть жизни; щелчок по цели — по ней,
    // на её месте новая; мимо всех — промах.
    ScriptedRandom rng;
    rng.ints({100, 100, 400, 300, 700, 450, 200, 400});
    MeasureOptions o = preset(kClassic);
    o.targets = 3;
    o.grows = false;
    Game g(o, rng, kT0);
    ASSERT_EQ(g.targets().size(), 3U);
    EXPECT_EQ(g.targets()[0].spawned_at(), kT0);
    EXPECT_EQ(g.targets()[1].spawned_at(), kT0 + ms(1000) / 3);
    EXPECT_EQ(g.targets()[2].spawned_at(), kT0 + ms(1000) * 2 / 3);
    const Nanoseconds t = kT0 + ms(700);
    g.update(t, {});
    show(g, t);
    g.click(MouseButton::Left, {400, 300}, t + ms(10));
    EXPECT_EQ(g.hits(), 1);
    EXPECT_EQ(g.targets()[1].center(), (Vec2{200, 400})) << "новая — на месте средней";
    EXPECT_EQ(g.targets()[0].center(), (Vec2{100, 100}));
    g.click(MouseButton::Left, {550, 50}, t + ms(20));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.lives_left(), 14);
}

TEST(GameTargets, WrongButtonOnTopTargetIsMissNotHitBelow) {
    // Верхняя цель судит щелчок одна (D-56): не той кнопкой по ней —
    // промах, хоть под ней и цель нужного цвета.
    ScriptedRandom rng;
    rng.ints({400, 300, 0});  // первая — синяя (ЛКМ)
    for (int i = 0; i < kSpawnAttempts; ++i)
        rng.ints({400, 300});  // вторая — там же: места не нашлось
    rng.ints({1});             // красная (ПКМ)
    MeasureOptions o = preset(kTwoButtons);
    o.targets = 2;
    o.grows = false;
    o.bombs = false;
    Game g(o, rng, kT0);
    ASSERT_EQ(g.targets()[1].center(), g.targets()[0].center());
    ASSERT_EQ(g.targets()[1].color(), 1);
    const Nanoseconds t = kT0 + ms(600);
    g.update(t, {});
    show(g, t);
    g.click(MouseButton::Left, {400, 300}, t + ms(10));
    EXPECT_EQ(g.hits(), 0);
    EXPECT_EQ(g.misses(), 1);
    g.click(MouseButton::Right, {400, 300}, t + ms(20));
    EXPECT_EQ(g.hits(), 1) << "своей кнопкой — по верхней";
}

TEST(GameTargets, FirstTargetsAreNeverBombs) {
    // unit() = 0 — бомба всякий раз, когда можно: первые N целей — нет.
    ScriptedRandom rng;
    rng.units({0, 0, 0, 0, 0, 0}).ints({100, 100, 400, 300, 700, 450, 200, 400});
    MeasureOptions o = preset(kClassic);
    o.targets = 3;
    o.grows = false;
    Game g(o, rng, kT0);
    for (const Target& t : g.targets())
        EXPECT_FALSE(t.is_bomb());
    const Nanoseconds t = kT0 + ms(700);
    show(g, t);
    g.click(MouseButton::Left, g.targets()[0].center(), t + ms(10));
    EXPECT_TRUE(g.targets()[0].is_bomb()) << "четвёртая цель уже может быть бомбой";
}

TEST(GameTargets, TargetNotYetShownTakesNoHover) {
    ScriptedRandom rng;
    rng.ints({100, 100, 600, 400});
    MeasureOptions o = preset(kTracking);
    o.targets = 2;
    o.moving = false;
    Game g(o, rng, kT0);
    const Nanoseconds second = g.targets()[1].spawned_at();
    ASSERT_GT(second, kT0 + ms(500));
    // Курсор на месте второй цели до её появления — наводки нет.
    for (Nanoseconds t = kT0; t < second; t += ms(16))
        g.update(t, {600, 400});
    EXPECT_EQ(g.targets()[1].hover_progress(), 0U);
    EXPECT_EQ(g.targets()[1].center(), (Vec2{600, 400})) << "и не сдвинулась";
}

TEST(GameSpeedup, LifetimeShrinksEveryTenHitsDownTo300) {
    // Ускорение (D-57): ступень — каждые 10 попаданий; жизнь новых целей ×0,9,
    // не меньше 300 мс; скорость ×1,1. Генератор пуст: цель всегда в одном
    // месте, скорость — 60 px/с.
    ScriptedRandom rng;
    MeasureOptions o = preset(kClassic);
    o.grows = false;
    o.bombs = false;
    o.moving = true;
    o.speedup = true;
    Game g(o, rng, kT0);
    const auto life = [&] { return g.target().expires_at() - g.target().spawned_at(); };
    const auto speed = [&] { return std::hypot(g.target().velocity().x, g.target().velocity().y); };
    EXPECT_EQ(life(), ms(1000));
    EXPECT_DOUBLE_EQ(speed(), 60.0);
    Nanoseconds t = kT0;
    const auto hit_once = [&] {
        t += ms(20);
        show(g, t);
        g.click(MouseButton::Left, g.target().center(), t + ms(5));
    };
    for (int i = 0; i < 9; ++i)
        hit_once();
    EXPECT_EQ(g.speed_step(), 0);
    EXPECT_EQ(life(), ms(1000));
    hit_once();
    EXPECT_EQ(g.speed_step(), 1);
    EXPECT_EQ(life(), ms(900));
    EXPECT_NEAR(speed(), 66.0, 1e-9);
    for (int i = 0; i < 190; ++i)
        hit_once();
    EXPECT_EQ(g.speed_step(), 20);
    EXPECT_EQ(life(), ms(300)) << "не меньше 300 мс";
    EXPECT_EQ(g.hits(), 200);
}

TEST(GameSpeedup, OffKeepsLifetime) {
    ScriptedRandom rng;
    MeasureOptions o = preset(kClassic);
    o.grows = false;
    o.bombs = false;
    Game g(o, rng, kT0);
    Nanoseconds t = kT0;
    for (int i = 0; i < 30; ++i) {
        t += ms(20);
        show(g, t);
        g.click(MouseButton::Left, g.target().center(), t + ms(5));
    }
    EXPECT_EQ(g.speed_step(), 0);
    EXPECT_EQ(g.target().expires_at() - g.target().spawned_at(), ms(1000));
}

TEST(Game, ScreenClickBeforeShownIsFalseStart) {
    ScriptedRandom rng;
    rng.ints({1500, 1200});
    MeasureOptions o = preset(kScreen);
    o.ending = Ending::Lives;
    o.lives = 2;
    Game g(o, rng, kT0);
    // Смена в логике уже была, но кадр с ней ещё не показан — тоже фальстарт.
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1600));
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.hits(), 0);
    EXPECT_EQ(g.lives_left(), 1);
    EXPECT_EQ(g.take_events().at(0).kind, GameEventKind::FalseStart);
    EXPECT_FALSE(g.signal_lit(kT0 + ms(2799))) << "фальстарт начинает паузу заново";
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(2000));
    EXPECT_TRUE(g.over());
    EXPECT_EQ(g.end_reason(), EndReason::Lives);
}

TEST(Game, HoverRunHasNoBombs) {
    MeasureOptions o = preset(kTracking);
    o.bombs = true;
    EXPECT_FALSE(target_rules(o).bombs) << "наведение без бомб: щёлкать их нечем";
}

TEST(Median, OddEvenAndEmpty) {
    EXPECT_DOUBLE_EQ(median({}), 0);
    EXPECT_DOUBLE_EQ(median({300, 100, 200}), 200);
    EXPECT_DOUBLE_EQ(median({400, 100, 300, 200}), 250);
    std::vector<double> mostly_300(19, 300.0);
    mostly_300.push_back(2000);
    EXPECT_DOUBLE_EQ(median(mostly_300), 300) << "одна долгая реакция медиану не сдвигает";
}

// ---- 3D (D-58, D-60, D-61) ----

constexpr int kPeek = 5;
constexpr int kRange = 6;
constexpr int kDoors = 8;
constexpr int kPrefire = 9;
constexpr int kDash = 10;
constexpr int kWave = 11;
constexpr int kFlank = 12;
constexpr int kStrafe = 13;
constexpr int kVertical = 14;

Vec2 look(View v) {
    return {v.yaw, v.pitch};
}

// Взгляд на голову противника slot в момент t.
Vec2 at_head(const Game& g, std::size_t slot, Nanoseconds t) {
    return look(view_at(head_center(g.enemies().at(slot).peek.enemy_at(t)), g.spot()));
}

TEST(GamePeek, HeadHitReactionFromShownFrameDoublePoints) {
    // Пауза — 1 с, слева, середина глубины; выход — за 0,3 с.
    ScriptedRandom rng;
    Game g(preset(kPeek), rng, kT0);
    ASSERT_EQ(g.enemies().size(), 1U);
    const Nanoseconds t = kT0 + ms(1500);
    g.update(t, at_head(g, 0, t));
    g.frame_presented(t, t + ms(2));
    ASSERT_EQ(g.enemies().front().shown, t + ms(2));
    g.click(MouseButton::Left, at_head(g, 0, t + ms(200)), t + ms(200));
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.front().kind, GameEventKind::Hit);
    EXPECT_EQ(events.front().reaction, ms(198));
    EXPECT_DOUBLE_EQ(events.front().accuracy, 1.0) << "в голову — 100 %";
    EXPECT_EQ(events.front().points, 2 * kBasePoints);
    EXPECT_GT(g.enemies().front().peek.x_at(t + ms(3000)), -100.0) << "следующий выход";
    EXPECT_FALSE(g.enemies().front().shown);
}

TEST(GamePeek, DoorsHitFromEveryEdge) {
    // Два прохода (D-66): пауза 1 с, край side прохода door; выстрел в
    // голову через 200 мс после показа — попадание с реакцией от кадра
    // показа.
    for (const int door : {0, 1})
        for (const int side : {0, 1}) {
            ScriptedRandom rng;
            rng.ints({1000, side, door});
            Game g(preset(kDoors), rng, kT0);
            ASSERT_EQ(g.options().arena, Arena::Doors);
            const Peek& peek = g.enemies().front().peek;
            EXPECT_EQ(peek.door(), door == 0 ? -1 : 1);
            EXPECT_EQ(peek.side(), side == 0 ? -1 : 1);
            const Nanoseconds t = kT0 + ms(1500);
            g.update(t, at_head(g, 0, t));
            g.frame_presented(t, t + ms(2));
            ASSERT_EQ(g.enemies().front().shown, t + ms(2)) << door << side;
            g.click(MouseButton::Left, at_head(g, 0, t + ms(200)), t + ms(200));
            const std::vector<GameEvent> events = g.take_events();
            ASSERT_EQ(events.size(), 1U);
            EXPECT_EQ(events.front().kind, GameEventKind::Hit) << door << side;
            EXPECT_EQ(events.front().reaction, ms(198));
        }
}

TEST(GamePrefire, AimAngleAtTheShownFrame) {
    // Префайр (D-67): угол от прицела до головы в кадре показа; взгляд прямо
    // на голову — 0°, на 10° в сторону — 10°; в итоге — среднее.
    for (const double off : {0.0, 10.0}) {
        ScriptedRandom rng;
        Game g(preset(kPrefire), rng, kT0);
        ASSERT_TRUE(g.options().prefire);
        EXPECT_FALSE(g.aim_angle()) << "показов ещё не было";
        const Nanoseconds t = kT0 + ms(1500);
        const Vec2 head = at_head(g, 0, t);
        g.update(t, {head.x + off, head.y});
        g.frame_presented(t, t + ms(2));
        ASSERT_TRUE(g.enemies().front().shown) << off;
        EXPECT_NEAR(g.aim_angle().value_or(-1), off, 1e-6);
        EXPECT_NEAR(g.summary().aim_angle_deg, off, 1e-6);
    }
    // Без префайра угла нет.
    ScriptedRandom rng;
    Game plain(preset(kPeek), rng, kT0);
    const Nanoseconds t = kT0 + ms(1500);
    plain.update(t, at_head(plain, 0, t));
    plain.frame_presented(t, t + ms(2));
    ASSERT_TRUE(plain.enemies().front().shown);
    EXPECT_FALSE(plain.aim_angle());
    EXPECT_DOUBLE_EQ(plain.summary().aim_angle_deg, 0.0);
}

TEST(GamePrefire, MarkIsAtTheCornerOfTheExit) {
    // Метка — угол укрытия со стороны выхода, ближний к игроку: выход —
    // из-за него, и голова в кадре показа — рядом с ним.
    for (const int side : {0, 1}) {
        ScriptedRandom rng;
        rng.ints({1000, side});
        Game g(preset(kPrefire), rng, kT0);
        const Peek& p = g.enemies().front().peek;
        const Vec3 corner = p.exit_corner();
        EXPECT_DOUBLE_EQ(corner.x, side == 0 ? -kGapHalf : kGapHalf);
        EXPECT_DOUBLE_EQ(corner.z, kWallNear);
        // Прицел — на середине метки (высота головы); кадры — каждые 16 мс.
        const Vec2 mark = look(view_at({corner.x, (kBodyHeight + kHeadTop) / 2, corner.z}));
        for (Nanoseconds t = kT0; t < kT0 + ms(2000) && !g.enemies().front().shown; t += ms(16)) {
            g.update(t, mark);
            g.frame_presented(t, t + ms(2));
        }
        ASSERT_TRUE(g.enemies().front().shown) << side;
        EXPECT_LT(g.aim_angle().value_or(99), 3.0) << "прицел на метке — голова рядом";
    }
}

// ---- Признаки перед выходом в 3D (D-86) ----

MeasureOptions peek_with_cue() {
    MeasureOptions o = preset(kPeek);
    o.cue = true;
    return o;
}

TEST(GameCue3D, ShadowAndStepsBeforeExitFromItsSide) {
    // Пауза 1 с, край side; признак — за 0,7 с до выхода, настоящий: шаги —
    // один раз, со стороны выхода; тень — до показа; реакция — от показа.
    for (const int side : {0, 1}) {
        ScriptedRandom rng;
        rng.ints({1000, side, 700});
        rng.units({0.5, 0.5, 0.5});
        Game g(peek_with_cue(), rng, kT0);
        const Game::Enemy3D& e = g.enemies().front();
        ASSERT_EQ(e.cue_at, kT0 + ms(300));
        ASSERT_FALSE(e.false_cue);
        EXPECT_FALSE(g.cue_shown(e, kT0 + ms(299)));
        g.update(kT0 + ms(299), {});
        EXPECT_TRUE(g.take_events().empty());
        g.update(kT0 + ms(300), {});
        std::vector<GameEvent> events = g.take_events();
        ASSERT_EQ(events.size(), 1U) << side;
        EXPECT_EQ(events.front().kind, GameEventKind::Cue);
        // Выход слева — шаги слева, справа — справа.
        EXPECT_GT(events.front().pan * (side == 0 ? -1.0 : 1.0), 0.1) << side;
        g.update(kT0 + ms(400), {});
        EXPECT_TRUE(g.take_events().empty()) << "шаги — один раз";
        EXPECT_TRUE(g.cue_shown(e, kT0 + ms(1000)));
        // Тень — вдоль края укрытия со стороны выхода, от угла — в проход и
        // до противника.
        const Box shadow = e.peek.shadow();
        const Vec3 corner = e.peek.exit_corner();
        EXPECT_DOUBLE_EQ(side == 0 ? shadow.min.x : shadow.max.x, corner.x);
        EXPECT_NEAR(shadow.max.x - shadow.min.x, kShadowOut, 1e-9);
        EXPECT_LT(shadow.max.y, 0.05) << "на полу";
        EXPECT_LT(shadow.min.z, corner.z);
        EXPECT_GT(shadow.max.z, e.peek.enemy_at(kT0 + ms(1500)).body.min.z) << "до противника";
        const Nanoseconds t = kT0 + ms(1500);
        g.update(t, at_head(g, 0, t));
        g.frame_presented(t, t + ms(2));
        ASSERT_TRUE(e.shown) << side;
        EXPECT_FALSE(g.cue_shown(e, t + ms(2))) << "показан — тени нет";
        EXPECT_NEAR(g.aim_angle().value_or(-1), 0.0, 1e-6) << "угол — как у префайра";
        g.click(MouseButton::Left, at_head(g, 0, t + ms(200)), t + ms(200));
        events = g.take_events();
        ASSERT_EQ(events.size(), 1U);
        EXPECT_EQ(events.front().kind, GameEventKind::Hit);
        EXPECT_EQ(events.front().reaction, ms(198)) << "от показа, не от признака";
        EXPECT_EQ(g.summary().cue_false, 0);
    }
}

TEST(GameCue3D, FalseCueNobodyExitsShotAfterItIsFalseStart) {
    ScriptedRandom rng;
    rng.ints({1000, 0, 700});
    rng.units({0.5, 0.5, 0.1});  // ложный (< 20 %)
    Game g(peek_with_cue(), rng, kT0);
    ASSERT_TRUE(g.enemies().front().false_cue);
    g.update(kT0 + ms(300), {});
    ASSERT_EQ(g.take_events().size(), 1U);
    EXPECT_EQ(g.summary().cue_false, 1) << "ложный — в счёте с показа";
    // Выхода нет: взгляд — на место выхода, а противника не видно.
    const Nanoseconds t = kT0 + ms(1500);
    g.update(t, {});
    g.frame_presented(t, t + ms(2));
    EXPECT_FALSE(g.enemies().front().shown) << "за ложным признаком — никого";
    EXPECT_TRUE(g.cue_shown(g.enemies().front(), t)) << "тень — до конца окна";
    g.click(MouseButton::Left, {}, t + ms(100));
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.front().kind, GameEventKind::FalseStart);
    const GameSummary s = g.summary();
    EXPECT_EQ(s.misses, 1);
    EXPECT_EQ(s.cue_false_clicks, 1);
    EXPECT_EQ(g.lives_left(), kDefaults.lives - 1);
    // Новый выход — после новой паузы, признак у него настоящий.
    EXPECT_FALSE(g.enemies().front().false_cue);
}

TEST(GameCue3D, ShotRightAfterFalseCueBeforeTheFrameCountsIt) {
    // Щелчки кадра разбираются раньше update: выстрел после ложного
    // признака, который кадр ещё не отметил, — и признак в счёте.
    ScriptedRandom rng;
    rng.ints({1000, 0, 700});
    rng.units({0.5, 0.5, 0.1});
    Game g(peek_with_cue(), rng, kT0);
    g.update(kT0 + ms(290), {});
    g.click(MouseButton::Left, {}, kT0 + ms(310));
    const GameSummary s = g.summary();
    EXPECT_EQ(s.cue_false, 1);
    EXPECT_EQ(s.cue_false_clicks, 1);
    EXPECT_EQ(s.misses, 1);
}

TEST(GameCue3D, FalseCueWindowEndsWithoutPenalty) {
    ScriptedRandom rng;
    rng.ints({1000, 0, 700});
    rng.units({0.5, 0.5, 0.0});
    Game g(peek_with_cue(), rng, kT0);
    // Окно — до несостоявшегося выхода и ещё kCatchWindow.
    EXPECT_TRUE(g.cue_shown(g.enemies().front(), kT0 + ms(2499)));
    for (Nanoseconds t = kT0; t <= kT0 + ms(2600); t += ms(10)) {
        g.update(t, {});
        g.frame_presented(t, t + ms(1));
    }
    EXPECT_FALSE(g.enemies().front().false_cue) << "новая проба";
    const GameSummary s = g.summary();
    EXPECT_EQ(s.cue_false, 1);
    EXPECT_EQ(s.cue_false_clicks, 0);
    EXPECT_EQ(s.expired, 0) << "не выходил — не пропущен";
    EXPECT_EQ(g.lives_left(), kDefaults.lives);
}

TEST(GameCue3D, WithoutOptionRandomStepsAreTheSame) {
    // Признак — два шага генератора на выход, только с опцией.
    for (const bool with : {false, true}) {
        CountingRandom rng;
        MeasureOptions o = peek_with_cue();
        o.cue = with;
        const Game g(o, rng, kT0);
        EXPECT_EQ(rng.units, with ? 3 : 2) << (with ? "с опцией" : "без опции");
        EXPECT_EQ(rng.betweens, with ? 3 : 2) << (with ? "с опцией" : "без опции");
        EXPECT_EQ(g.enemies().front().cue_at.has_value(), with);
    }
}

TEST(GamePeek, DashHitOnTheRunAndMissedRunIsExpired) {
    // Перебежка (D-66): выстрел в голову бегущему — попадание с реакцией от
    // показа; добежал до ящика не взятым — пропуск и минус жизнь.
    ScriptedRandom rng;
    Game g(preset(kDash), rng, kT0);
    ASSERT_TRUE(g.enemies().front().peek.dash_to().has_value());
    Nanoseconds t = kT0;
    while (!g.enemies().front().shown && t < kT0 + ms(10'000)) {
        t += ms(16);
        g.update(t, at_head(g, 0, t));
        g.frame_presented(t, t + ms(2));
    }
    ASSERT_TRUE(g.enemies().front().shown);
    g.click(MouseButton::Left, at_head(g, 0, t + ms(100)), t + ms(100));
    std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.front().kind, GameEventKind::Hit);
    // Следующая — не трогать: добежит и скроется.
    const int lives = g.lives_left();
    for (Nanoseconds u = t + ms(116); u < t + ms(30'000) && g.summary().expired == 0; u += ms(16)) {
        g.update(u, {0.0, 80.0});
        g.frame_presented(u, u + ms(2));
    }
    EXPECT_EQ(g.summary().expired, 1);
    EXPECT_EQ(g.lives_left(), lives - 1);
}

TEST(GamePeek, ShotWhenNobodyIsVisibleIsFalseStart) {
    ScriptedRandom rng;
    Game g(preset(kPeek), rng, kT0);
    g.update(kT0 + ms(500), {});
    g.frame_presented(kT0 + ms(500), kT0 + ms(502));
    g.click(MouseButton::Left, {}, kT0 + ms(510));
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.front().kind, GameEventKind::FalseStart);
    EXPECT_EQ(g.misses(), 1);
    EXPECT_EQ(g.lives_left(), kDefaults.lives - 1);
    // Вышел, но не виден (взгляд — назад): выстрел — тоже фальстарт, а
    // противник выходит заново.
    const Nanoseconds t = kT0 + ms(2000);
    g.update(t, {180.0, 0.0});
    g.frame_presented(t, t + ms(2));
    ASSERT_TRUE(g.enemies().front().peek.present(t));
    g.click(MouseButton::Left, {180.0, 0.0}, t + ms(5));
    EXPECT_EQ(g.take_events().front().kind, GameEventKind::FalseStart);
    EXPECT_FALSE(g.enemies().front().peek.present(t + ms(5))) << "выход — заново, после паузы";
}

TEST(GamePeek, GoneUnhitIsExpired) {
    ScriptedRandom rng;
    Game g(preset(kPeek), rng, kT0);
    for (Nanoseconds t = kT0; t < kT0 + ms(4000); t += ms(10)) {
        g.update(t, at_head(g, 0, t));
        g.frame_presented(t, t + ms(1));
    }
    std::vector<GameEvent> events = g.take_events();
    ASSERT_FALSE(events.empty());
    EXPECT_EQ(events.front().kind, GameEventKind::Expired);
    EXPECT_EQ(g.lives_left(), kDefaults.lives - 1);
}

TEST(GamePeek, ThreeEnemiesEachCountsFromItsOwnShow) {
    // Площадка, три противника (D-61): каждый со своей паузой; реакция — от
    // показа того, в кого попал; вместе в одном месте не выходят.
    MeasureOptions o = preset(kRange);
    o.targets = 3;
    EngineRandom rng(20261018U);
    Game g(o, rng, kT0);
    ASSERT_EQ(g.enemies().size(), 3U);
    std::vector<int> hit_slots(3, 0);
    for (Nanoseconds t = kT0; t < kT0 + ms(30'000) && !g.over(); t += ms(5)) {
        // Вышедший противник, на которого смотрит бот; нет — kNobody.
        constexpr std::size_t kNobody = 99;
        std::size_t aim = kNobody;
        for (std::size_t i = 0; i < g.enemies().size() && aim == kNobody; ++i)
            if (g.enemies()[i].peek.present(t)) aim = i;
        g.update(t, aim != kNobody ? at_head(g, aim, t) : look(g.view()));
        g.frame_presented(t, t + ms(1));
        for (std::size_t i = 0; i < g.enemies().size(); ++i)
            for (std::size_t j = i + 1; j < g.enemies().size(); ++j)
                EXPECT_FALSE(g.enemies()[i].peek.present(t) && g.enemies()[j].peek.present(t) &&
                             g.enemies()[i].peek.overlaps(g.enemies()[j].peek));
        if (aim == kNobody) continue;
        const Nanoseconds shown = g.enemies().at(aim).shown.value_or(t);
        if (t < shown + ms(180)) continue;
        g.click(MouseButton::Left, at_head(g, aim, t), t);
        ASSERT_FALSE(g.reactions().empty());
        EXPECT_EQ(g.reactions().back(), t - shown) << "от показа того, в кого попал";
        ++hit_slots.at(aim);
    }
    EXPECT_EQ(g.hits(), hit_slots[0] + hit_slots[1] + hit_slots[2]);
    for (const int n : hit_slots)
        EXPECT_GT(n, 0) << "каждый противник засчитывается";
    EXPECT_EQ(g.misses(), 0);
}

// ---- Волна (D-103) ----

// Первый в волне противник, который вышел и ещё не снят; нет — kNobody.
constexpr std::size_t kNobody = 99;
std::size_t first_out(const Game& g, Nanoseconds t) {
    for (std::size_t i = 0; i < g.enemies().size(); ++i)
        if (!g.enemies()[i].done && g.enemies()[i].peek.present(t)) return i;
    return kNobody;
}

TEST(GameWave, AllComeOutAtOnceFromDifferentCrates) {
    // Волна: одна пауза на всех, выходы — из-за разных ящиков дальности.
    EngineRandom rng(20261025U);
    const Game g(preset(kWave), rng, kT0);
    ASSERT_TRUE(g.options().wave);
    ASSERT_EQ(g.enemies().size(), 3U);
    Nanoseconds t = kT0;
    while (first_out(g, t) == kNobody && t < kT0 + ms(5000))
        t += ms(5);
    for (const Game::Enemy3D& e : g.enemies()) {
        ASSERT_FALSE(e.waiting);
        EXPECT_TRUE(e.peek.present(t)) << "все — в одно время";
    }
    for (std::size_t i = 0; i < 3; ++i)
        for (std::size_t j = i + 1; j < 3; ++j)
            EXPECT_FALSE(g.enemies()[i].peek.overlaps(g.enemies()[j].peek)) << i << j;
}

TEST(GameWave, TimePerEnemyFromWaveShowThenFromPreviousHit) {
    // Время на противника: у первого — от показа волны, у следующих — от
    // предыдущего попадания, без вычета опроса мыши; сняты все — новая
    // волна после паузы.
    EngineRandom rng(20261025U);
    Game g(preset(kWave), rng, kT0);
    g.set_input_delay(ms(1));
    std::optional<Nanoseconds> wave_shown;
    std::optional<Nanoseconds> last_hit;
    std::vector<Nanoseconds> expected;
    Nanoseconds t = kT0;
    for (; t < kT0 + ms(20'000) && g.hits() < 3; t += ms(5)) {
        const std::size_t aim = first_out(g, t);
        g.update(t, aim != kNobody ? at_head(g, aim, t) : look(g.view()));
        g.frame_presented(t, t + ms(1));
        for (const Game::Enemy3D& e : g.enemies())
            if (e.shown && !wave_shown) wave_shown = e.shown;
        if (aim == kNobody || !g.enemies().at(aim).shown || !wave_shown) continue;
        const Nanoseconds from = last_hit.value_or(*wave_shown);
        if (t < from + ms(150)) continue;
        g.click(MouseButton::Left, at_head(g, aim, t), t);
        ASSERT_EQ(g.take_events().back().kind, GameEventKind::Hit);
        expected.push_back(t - from);
        last_hit = t;
    }
    ASSERT_EQ(g.hits(), 3);
    EXPECT_EQ(g.reactions(), expected);
    const std::vector<Nanoseconds> net = g.net_reactions();
    ASSERT_EQ(net.size(), 3U);
    EXPECT_EQ(net[0], expected[0] - ms(1)) << "у первого — вычет, как у реакции";
    EXPECT_EQ(net[1], expected[1]) << "щелчок к щелчку — без вычета";
    EXPECT_EQ(net[2], expected[2]);
    // Новая волна — заново, после паузы: никого нет, показов нет.
    for (const Game::Enemy3D& e : g.enemies()) {
        EXPECT_FALSE(e.done);
        EXPECT_FALSE(e.shown);
        EXPECT_FALSE(e.peek.present(t));
    }
}

TEST(GameWave, FalseStartOnlyBeforeTheWaveShows) {
    // До показа волны выстрел — фальстарт и волна заново; после первого
    // попадания выстрел мимо — промах, а не фальстарт.
    EngineRandom rng(20261025U);
    Game g(preset(kWave), rng, kT0);
    g.update(kT0 + ms(100), {});
    g.click(MouseButton::Left, {}, kT0 + ms(110));
    EXPECT_EQ(g.take_events().back().kind, GameEventKind::FalseStart);
    Nanoseconds t = kT0 + ms(110);
    for (; t < kT0 + ms(20'000) && g.hits() == 0; t += ms(5)) {
        const std::size_t aim = first_out(g, t);
        g.update(t, aim != kNobody ? at_head(g, aim, t) : look(g.view()));
        g.frame_presented(t, t + ms(1));
        const std::optional<Nanoseconds> shown =
            aim != kNobody ? g.enemies().at(aim).shown : std::nullopt;
        if (!shown || t < *shown + ms(150)) continue;
        g.click(MouseButton::Left, at_head(g, aim, t), t);
    }
    ASSERT_EQ(g.hits(), 1);
    g.take_events();
    g.click(MouseButton::Left, {0.0, 80.0}, t);  // в небо
    EXPECT_EQ(g.take_events().back().kind, GameEventKind::Miss);
    EXPECT_EQ(std::ranges::count_if(g.enemies(), &Game::Enemy3D::done), 1)
        << "волна та же: снятый остаётся снятым";
}

TEST(GameWave, GoneUnhitAreExpiredNextWaveAfterAll) {
    // Не тронутые — уходят: каждый — пропуск и минус жизнь; новая волна —
    // когда ушли все.
    EngineRandom rng(20261025U);
    Game g(preset(kWave), rng, kT0);
    Nanoseconds t = kT0;
    for (; t < kT0 + ms(15'000) && g.summary().expired < 3; t += ms(5)) {
        g.update(t, {0.0, 80.0});
        g.frame_presented(t, t + ms(1));
    }
    EXPECT_EQ(g.summary().expired, 3);
    EXPECT_EQ(g.lives_left(), kDefaults.lives - 3);
    for (const Game::Enemy3D& e : g.enemies())
        EXPECT_FALSE(e.done) << "новая волна";
}

// ---- Сбоку и сзади (D-103) ----

// Направление на противника в укрытии с места игрока, градусы от взгляда.
double off_view(const Game& g, const Game::Enemy3D& e, Nanoseconds t) {
    const double x = e.peek.x_at(t) - g.spot().x;
    const double z = e.peek.z_at(t) - g.spot().z;
    const double bearing = std::atan2(x, z) * 180.0 / std::numbers::pi;
    return std::abs(std::remainder(bearing - g.view().yaw, 360.0));
}

TEST(GameFlank, StepsBeforeExitAlwaysFromItsSide) {
    // Пауза 1 с; взгляд вперёд — ящики на 90–270°: первый — справа (90°),
    // пятый — слева (−90°). Шаги — за 0,7 с до выхода, всегда и без
    // ложных, без опции «Признаки»; тени нет.
    for (const int k : {0, 4}) {
        ScriptedRandom rng;
        rng.ints({1000, 1, k, 700});
        Game g(preset(kFlank), rng, kT0);
        ASSERT_EQ(g.options().arena, Arena::Ring);
        EXPECT_FALSE(g.options().cue);
        const Game::Enemy3D& e = g.enemies().front();
        ASSERT_FALSE(e.waiting);
        ASSERT_EQ(e.cue_at, kT0 + ms(300));
        EXPECT_FALSE(e.false_cue);
        EXPECT_NEAR(off_view(g, e, kT0), 90.0, 1e-6);
        g.update(kT0 + ms(299), {});
        EXPECT_TRUE(g.take_events().empty());
        g.update(kT0 + ms(300), {});
        const std::vector<GameEvent> events = g.take_events();
        ASSERT_EQ(events.size(), 1U) << k;
        EXPECT_EQ(events.front().kind, GameEventKind::Cue);
        EXPECT_GT(events.front().pan * (k == 0 ? 1.0 : -1.0), 0.9) << "шаги — с его стороны";
        EXPECT_EQ(g.summary().cue_false, 0);
    }
}

TEST(GameFlank, ReactionFromTheFirstFrameInSightWithTheTurn) {
    // Противник справа, игрок смотрит вперёд: на экране его нет, но сцена
    // его не закрывает — показ с этого кадра; реакция — с разворотом.
    ScriptedRandom rng;
    rng.ints({1000, 1, 0, 700});
    Game g(preset(kFlank), rng, kT0);
    const Game::Enemy3D& e = g.enemies().front();
    Nanoseconds t = kT0;
    while (!e.peek.in_sight(t, g.spot()) && t < kT0 + ms(3000)) {
        g.update(t, {});
        g.frame_presented(t, t + ms(2));
        t += ms(5);
    }
    ASSERT_FALSE(e.shown) << "в укрытии — не показан";
    g.update(t, {});
    EXPECT_FALSE(e.peek.visible(t, g.view(), g.field(), g.spot())) << "вне поля зрения";
    g.frame_presented(t, t + ms(2));
    ASSERT_EQ(e.shown, t + ms(2));
    const Nanoseconds shot = t + ms(400);
    g.update(shot, at_head(g, 0, shot));
    g.click(MouseButton::Left, at_head(g, 0, shot), shot);
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_FALSE(events.empty());
    EXPECT_EQ(events.back().kind, GameEventKind::Hit);
    EXPECT_EQ(events.back().reaction, ms(398));
    EXPECT_FALSE(g.aim_angle()) << "угла наводки у круга нет";
}

TEST(GameFlank, EveryNextExitIsOutOfTheViewAtItsPause) {
    // Взгляд — за противником; новый выход — из-за ящика в 60° от взгляда
    // в начале паузы и дальше, шаги — перед каждым.
    EngineRandom rng(20261025U);
    Game g(preset(kFlank), rng, kT0);
    int checked = 0;
    Nanoseconds t = kT0;
    for (; t < kT0 + ms(60'000) && g.hits() < 8; t += ms(5)) {
        const Game::Enemy3D& e = g.enemies().front();
        g.update(t, e.peek.present(t) ? at_head(g, 0, t) : look(g.view()));
        g.frame_presented(t, t + ms(1));
        if (!e.shown || t < *e.shown + ms(250)) continue;
        g.click(MouseButton::Left, at_head(g, 0, t), t);
        ASSERT_EQ(g.take_events().back().kind, GameEventKind::Hit);
        if (e.waiting) continue;
        EXPECT_GE(off_view(g, e, t), kFlankMinAngle - 1e-6);
        EXPECT_TRUE(e.cue_at && !e.false_cue);
        ++checked;
    }
    EXPECT_EQ(g.hits(), 8);
    EXPECT_GE(checked, 6);
    EXPECT_EQ(g.misses(), 0);
}

// ---- Вертикаль (D-103) ----

TEST(GameVertical, TopFloorHitReactionFromShownFrame) {
    // Пауза 1 с, выход справа из среднего окна верхнего этажа: показ — по
    // кадру, выстрел в голову вверх — попадание с реакцией от показа.
    ScriptedRandom rng;
    rng.ints({1000, 1, 2, 1}).units({0.5, 0.5});
    Game g(preset(kVertical), rng, kT0);
    ASSERT_EQ(g.options().arena, Arena::Facade);
    const Game::Enemy3D& e = g.enemies().front();
    ASSERT_FALSE(e.waiting);
    EXPECT_DOUBLE_EQ(e.peek.ground(), 2 * kFloorHeight);
    const Nanoseconds t = e.peek.out_at() + ms(100);
    g.update(t, at_head(g, 0, t));
    EXPECT_GT(g.view().pitch, 20.0);
    g.frame_presented(t, t + ms(2));
    ASSERT_EQ(e.shown, t + ms(2));
    g.click(MouseButton::Left, at_head(g, 0, t + ms(200)), t + ms(200));
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_EQ(events.size(), 1U);
    EXPECT_EQ(events.front().kind, GameEventKind::Hit);
    EXPECT_EQ(events.front().reaction, ms(198));
    EXPECT_EQ(events.front().points, 2 * kBasePoints);
}

TEST(GameVertical, ExitsOnEveryFloor) {
    // Выходы — на всех трёх этажах, каждый честный.
    EngineRandom rng(20261025U);
    Game g(preset(kVertical), rng, kT0);
    std::array<int, kFloors> seen{};
    Nanoseconds t = kT0;
    for (; t < kT0 + ms(120'000) && g.hits() < 30; t += ms(5)) {
        const Game::Enemy3D& e = g.enemies().front();
        g.update(t, e.peek.present(t) ? at_head(g, 0, t) : look(g.view()));
        g.frame_presented(t, t + ms(1));
        if (!e.shown || t < *e.shown + ms(150)) continue;
        const auto level = static_cast<std::size_t>(std::lround(e.peek.ground() / kFloorHeight));
        g.click(MouseButton::Left, at_head(g, 0, t), t);
        ASSERT_EQ(g.take_events().back().kind, GameEventKind::Hit);
        ++seen.at(level);
    }
    EXPECT_EQ(g.hits(), 30);
    for (const int n : seen)
        EXPECT_GT(n, 0);
}

// ---- Стрейф (D-103) ----

// Прогон стрейфа кадрами по 5 мс до конца первого захода: взгляд — aim(t)
// (пусто — в небо); щелчок каждые 100 мс — не в счёт.
template <typename Aim>
Nanoseconds play_first_strafe(Game& g, Aim aim) {
    Nanoseconds t = kT0;
    for (; t < kT0 + ms(20'000) && g.summary().tracked + g.summary().expired == 0; t += ms(5)) {
        const std::optional<Vec2> view = aim(t);
        g.update(t, view.value_or(Vec2{0.0, 80.0}));
        g.frame_presented(t, t + ms(1));
        if ((t - kT0) % ms(100) == 0) g.click(MouseButton::Left, view.value_or(Vec2{}), t);
    }
    return t;
}

TEST(GameStrafe, HeldAllTheTimeIsCountedWithFullShare) {
    // Прицел на голове каждый кадр: заход засчитан, доля — 100 %; щелчки —
    // ни выстрелов, ни промахов.
    EngineRandom rng(20261025U);
    Game g(preset(kStrafe), rng, kT0);
    ASSERT_TRUE(g.strafe());
    ASSERT_EQ(g.enemies().size(), 1U);
    play_first_strafe(g, [&](Nanoseconds t) -> std::optional<Vec2> {
        if (!g.enemies().front().peek.present(t)) return std::nullopt;
        return at_head(g, 0, t);
    });
    const GameSummary s = g.summary();
    EXPECT_EQ(s.tracked, 1);
    EXPECT_EQ(s.expired, 0);
    EXPECT_NEAR(s.hold_pct, 100.0, 1e-9);
    EXPECT_EQ(s.shots, 0);
    EXPECT_EQ(s.misses, 0);
    EXPECT_EQ(s.score, round_half_even(kBasePoints * 2.0)) << "полное удержание — двойные очки";
    EXPECT_EQ(g.lives_left(), kDefaults.lives);
}

TEST(GameStrafe, UnderHalfIsAMissedEnemy) {
    // Прицел в небе: доля 0 — пропуск и минус жизнь, как ушедший.
    EngineRandom rng(20261025U);
    Game g(preset(kStrafe), rng, kT0);
    play_first_strafe(g, [](Nanoseconds) { return std::optional<Vec2>{}; });
    const GameSummary s = g.summary();
    EXPECT_EQ(s.tracked, 0);
    EXPECT_EQ(s.expired, 1);
    EXPECT_DOUBLE_EQ(s.hold_pct, 0.0);
    EXPECT_EQ(g.lives_left(), kDefaults.lives - 1);
    EXPECT_FALSE(g.return_median_ms()) << "возвратов не было";
}

TEST(GameStrafe, ReturnAfterReversalIsCountedOnlyForAnEarlySlip) {
    // Прицел на нём, после разворота — 100 мс мимо (сорвался сразу) и снова
    // на нём: возврат ~100 мс; после следующего разворота — мимо через
    // 0,4 с (позже kStrafeSlip): не в счёт.
    EngineRandom rng(20261025U);
    Game g(preset(kStrafe), rng, kT0);
    const Game::Enemy3D& e = g.enemies().front();
    const std::vector<Nanoseconds> turns = e.peek.turns();
    // Разворот с запасом до следующего — для срыва и возврата.
    std::optional<Nanoseconds> early;
    std::optional<Nanoseconds> late;
    for (std::size_t i = 0; i + 1 < turns.size(); ++i) {
        const Nanoseconds gap = turns[i + 1] - turns[i];
        if (!early && gap > ms(200)) {
            early = turns[i];
        } else if (early && gap > ms(550)) {
            late = turns[i];
            break;
        }
    }
    ASSERT_TRUE(early.has_value() && late.has_value()) << "развороты захода";
    const Nanoseconds early_turn = early.value_or(Nanoseconds{});
    const Nanoseconds late_turn = late.value_or(Nanoseconds{});
    play_first_strafe(g, [&](Nanoseconds t) -> std::optional<Vec2> {
        if (!e.peek.present(t)) return std::nullopt;
        if (t > early_turn && t <= early_turn + ms(100)) return std::nullopt;
        if (t > late_turn + ms(400) && t <= late_turn + ms(450)) return std::nullopt;
        return at_head(g, 0, t);
    });
    const std::optional<double> back = g.return_median_ms();
    ASSERT_TRUE(back.has_value());
    EXPECT_GE(back.value_or(0.0), 100.0);
    EXPECT_LE(back.value_or(0.0), 106.0) << "один возврат: поздний срыв не в счёт";
    EXPECT_NEAR(g.summary().return_ms, back.value_or(0.0), 1e-9);
    EXPECT_EQ(g.summary().tracked, 1);
}

TEST(GamePeek, NoExitWhilePlayerIsBehindTheWall) {
    // Игрок прошёл в проход и стоит за стеной: честного выхода нет —
    // противники ждут, а не выходят на виду из ниоткуда; ни пропусков, ни
    // жизней. Вернулся — выходы снова.
    EngineRandom rng(7U);
    Game g(preset(kPeek), rng, kT0);
    Nanoseconds t = kT0;
    for (; g.spot().z < 7.5; t += ms(10))
        g.update(t, {}, kWalkForward);
    const int lives = g.lives_left();
    bool seen_later = false;
    for (; t < kT0 + ms(40'000); t += ms(10)) {
        g.update(t, {});
        g.frame_presented(t, t + ms(1));
        if (t > kT0 + ms(8'000) && g.enemies().front().peek.present(t)) seen_later = true;
    }
    EXPECT_FALSE(seen_later) << "из-за спины игрока противник не выходит";
    EXPECT_GE(g.lives_left(), lives - 1) << "разве что выход, начатый до прохода";
    for (; g.spot().z > 0.5; t += ms(10))
        g.update(t, {}, kWalkBack);
    bool back = false;
    for (const Nanoseconds end = t + ms(10'000); t < end && !back; t += ms(10)) {
        g.update(t, {});
        back = g.enemies().front().peek.present(t);
    }
    EXPECT_TRUE(back) << "игрок вернулся — противник выходит";
}

TEST(GamePeek, WalkingMovesThePlayerWallsStop) {
    ScriptedRandom rng;
    Game g(preset(kPeek), rng, kT0);
    g.update(kT0 + ms(200), {}, kWalkForward);
    EXPECT_NEAR(g.spot().z, 1.0, 1e-9) << "5 м/с";
    g.update(kT0 + ms(400), {90.0, 0.0}, kWalkForward);
    EXPECT_NEAR(g.spot().x, 1.0, 1e-9) << "вперёд — по взгляду";
    g.update(kT0 + ms(5000), {90.0, 0.0}, kWalkForward);
    EXPECT_NEAR(g.spot().x, kWallHalfWidth - kPlayerRadius, 0.06) << "край сцены — стена";
}

TEST(GamePeek, CrouchSlowsTheStepAndLowersTheEyes) {
    // Присед (D-68): глаза ниже, шаг — 0,34 обычного.
    ScriptedRandom rng;
    Game g(preset(kPeek), rng, kT0);
    g.update(kT0 + ms(200), {}, kWalkCrouch);
    EXPECT_NEAR(g.spot().eye, kEyeHeight - kCrouchDrop, 1e-9);
    EXPECT_DOUBLE_EQ(g.stance().crouch, 1.0);
    g.update(kT0 + ms(1200), {}, kWalkCrouch | kWalkForward);
    EXPECT_NEAR(g.spot().z, kWalkSpeed * kCrouchSpeedShare, 1e-9);
    g.update(kT0 + ms(1400), {}, 0);
    EXPECT_NEAR(g.spot().eye, kEyeHeight, 1e-9) << "встал";
}

TEST(GamePeek, ShotFromTheJumpGoesFromRaisedEyes) {
    // Показ и выстрел — из глаз текущей высоты (D-68): в прыжке прицел на
    // голову — из поднятых глаз.
    ScriptedRandom rng;
    Game g(preset(kPeek), rng, kT0);
    g.update(kT0 + ms(1000), {});
    g.update(kT0 + ms(1300), {}, kWalkJump);
    const Nanoseconds t = kT0 + ms(1500);
    g.update(t, at_head(g, 0, t), kWalkJump);
    ASSERT_TRUE(airborne(g.stance()));
    EXPECT_GT(g.spot().eye, kEyeHeight + 1.0);
    g.frame_presented(t, t + ms(2));
    ASSERT_EQ(g.enemies().front().shown, t + ms(2));
    // Прицел, взятый из глаз стоя, из прыжка мимо головы.
    Spot standing = g.spot();
    standing.eye = kEyeHeight;
    const View low = view_at(head_center(g.enemies().front().peek.enemy_at(t)), standing);
    g.click(MouseButton::Left, look(low), t + ms(150));
    EXPECT_EQ(g.hits(), 0);
    g.click(MouseButton::Left, at_head(g, 0, t + ms(200)), t + ms(200));
    const std::vector<GameEvent> events = g.take_events();
    ASSERT_FALSE(events.empty());
    EXPECT_EQ(events.back().kind, GameEventKind::Hit);
    EXPECT_EQ(events.back().reaction, ms(198));
}

TEST(GameNet, HardwareCorrectionIsDeductedOnTop) {
    // Поправка набора (D-89) — сверх вывода кадра и опроса, не меньше нуля.
    ScriptedRandom rng;
    rng.ints({1500, 2000});
    Game g(preset(kScreen), rng, kT0);
    g.set_input_delay(polling_delay(ms(1)));
    g.set_correction("Монитор + мышь", ms(8));
    g.frame_presented(kT0 + ms(1500), kT0 + ms(1502));
    g.click(MouseButton::Left, {10, 10}, kT0 + ms(1752));
    EXPECT_EQ(g.net_reactions().back(), ms(250) - ms(1) / 2 - ms(8));
    const GameSummary s = g.summary();
    EXPECT_EQ(s.hardware, "Монитор + мышь");
    EXPECT_DOUBLE_EQ(s.correction_ms, 8.0);
    GameSummary only_correction;
    only_correction.correction_ms = 3.0;
    EXPECT_TRUE(deducted(only_correction)) << "поправка — тоже вычет";
    // Поправка больше реакции — чистая 0.
    ScriptedRandom fast;
    fast.ints({1500});
    Game g2(preset(kScreen), fast, kT0);
    g2.set_correction("X", ms(500));
    g2.frame_presented(kT0 + ms(1500), kT0 + ms(1502));
    g2.click(MouseButton::Left, {10, 10}, kT0 + ms(1752));
    EXPECT_EQ(g2.net_reactions().back(), 0U);
}

TEST(GameNet, PeekLightsAtEarliestRow) {
    // У 3D строки противника не считаются: свет — с начала вывода.
    ScriptedRandom rng;
    Game g(preset(kPeek), rng, kT0);
    const Nanoseconds t = kT0 + ms(1500);
    g.update(t, at_head(g, 0, t));
    g.frame_presented(t, t + ms(2));
    ASSERT_TRUE(g.frame_displayed(
        {.presented_at = t + ms(2),
         .out_at = t + ms(5),
         .scan = {.vblank = t + ms(5), .period = ms(10), .total_rows = 1000, .active_rows = 960}}));
    g.click(MouseButton::Left, at_head(g, 0, t + ms(200)), t + ms(200));
    EXPECT_EQ(g.take_events().at(0).net, ms(195));
}

}  // namespace
}  // namespace aim::core
