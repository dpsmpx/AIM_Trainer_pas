// Показ замера (D-101): бот попадает во всех видах мастера, не щёлкает
// раньше сигнала и в пустой пробе, замер начинается заново после конца и
// после kDemoLength; тот же seed — тот же показ.

#include "core/demo.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

namespace aim::core {
namespace {

constexpr Nanoseconds kFrame = 6'944'444;  // 144 Гц
constexpr Nanoseconds kT0 = ms(5000);

struct Shown {
    std::vector<GameEvent> events;
    int games = 0;
};

// Показ options длиной length кадрами 144 Гц.
Shown show(const MeasureOptions& options, Nanoseconds length, std::uint64_t seed = 7) {
    Demo demo(options, seed, kT0);
    Shown out;
    for (Nanoseconds now = kT0; now <= kT0 + length; now += kFrame) {
        for (const GameEvent& e : demo.update(now))
            out.events.push_back(e);
    }
    out.games = demo.games();
    return out;
}

int count(const Shown& s, GameEventKind kind) {
    return static_cast<int>(
        std::ranges::count_if(s.events, [&](const GameEvent& e) { return e.kind == kind; }));
}

struct Case {
    std::string name;
    MeasureOptions options;
};

std::vector<Case> cases() {
    std::vector<Case> out;
    out.reserve(kPresetCount + 4);
    for (int i = 0; i < kPresetCount; ++i)
        out.push_back(
            {std::string(kPresets.at(static_cast<std::size_t>(i)).name), preset_options(i, {})});
    MeasureOptions o = preset_options(0, {});
    o.choice = Buttons::Four;
    out.push_back({"цвет по кнопкам", o});
    o = preset_options(1, {});
    o.buttons = Buttons::Four;
    o.moving = true;
    o.targets = 3;
    out.push_back({"четыре кнопки, движение, три цели", o});
    o = preset_options(6, {});
    o.dash = Dash::Knife;
    out.push_back({"нож", o});
    o = preset_options(5, {});
    o.moving = true;
    o.targets = 2;
    out.push_back({"ходит, двое", o});
    return out;
}

TEST(Demo, BotScoresInEveryKind) {
    for (const Case& c : cases()) {
        const Shown s = show(c.options, ms(12'000));
        const int scored = count(s, GameEventKind::Hit) + count(s, GameEventKind::Tracked);
        // 3D выходит реже целей: за 12 с — хотя бы два попадания; заход
        // стрейфа (D-103) длится 3 с — хотя бы один.
        EXPECT_GE(scored, c.options.strafe != Strafe::None ? 1 : 2) << c.name;
        EXPECT_EQ(count(s, GameEventKind::FalseStart), 0) << c.name;
        EXPECT_EQ(count(s, GameEventKind::Bomb), 0) << c.name;
        // Промахи — редкость: бот щёлкает по цели.
        EXPECT_LE(count(s, GameEventKind::Miss), scored / 3) << c.name;
    }
}

TEST(Demo, CatchTrialsStayUnclicked) {
    MeasureOptions o = preset_options(0, {});
    o.catch_trials = true;
    o.cue = true;
    Demo demo(o, 3, kT0);
    for (Nanoseconds now = kT0; now <= kT0 + ms(14'000); now += kFrame)
        demo.update(now);
    EXPECT_GT(demo.game().catch_trials() + demo.game().cue_false(), 0);
    EXPECT_EQ(demo.game().catch_clicks(), 0);
    EXPECT_EQ(demo.game().cue_false_clicks(), 0);
}

TEST(Demo, StartsOverAfterEndAndLength) {
    // По времени 10 с: конец, через секунду — новый.
    MeasureOptions timed = preset_options(0, {});
    timed.duration_s = 10;
    EXPECT_EQ(show(timed, ms(10'900)).games, 1);
    EXPECT_EQ(show(timed, ms(11'100)).games, 2);
    // По жизням бот не кончает — новый через kDemoLength.
    const MeasureOptions lives = preset_options(1, {});
    EXPECT_EQ(show(lives, kDemoLength - kFrame).games, 1);
    EXPECT_EQ(show(lives, kDemoLength + kFrame).games, 2);
}

TEST(Demo, SameSeedSameShow) {
    const MeasureOptions o = preset_options(2, {});
    const Shown a = show(o, ms(6000), 11);
    const Shown b = show(o, ms(6000), 11);
    ASSERT_EQ(a.events.size(), b.events.size());
    for (std::size_t i = 0; i < a.events.size(); ++i) {
        EXPECT_EQ(a.events[i].kind, b.events[i].kind);
        EXPECT_EQ(a.events[i].position, b.events[i].position);
    }
    // Время назад — кадр пропущен.
    Demo demo(o, 11, kT0);
    demo.update(kT0 + ms(100));
    EXPECT_TRUE(demo.update(kT0).empty());
    EXPECT_EQ(demo.options(), normalized(o));
}

}  // namespace
}  // namespace aim::core
