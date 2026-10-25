// Реплей (D-39): замер, проигранный из записи, даёт тот же итог; текст файла
// читается в ту же запись; экран реплея ничего не записывает.

#include "core/replay.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/flow.h"
#include "scripted_random.h"

namespace aim::core {
namespace {

constexpr Nanoseconds kT0 = ms(2'000);
constexpr Nanoseconds kFrame = 6'944'444;  // 144 Гц

// Меню: щелчок запускает набор preset с общими настройками settings.
class PresetMenu final : public MenuInput {
public:
    explicit PresetMenu(int preset, PresetSettings settings = {}, int targets = 1,
                        bool speedup = false, bool cue = false)
        : preset_(preset), settings_(settings), targets_(targets), speedup_(speedup), cue_(cue) {}

    std::optional<RunPlan> click(const ClickInput& /*click*/) override {
        MeasureOptions o = preset_options(preset_, settings_);
        o.targets = targets_;
        o.speedup = speedup_;
        o.cue = cue_;
        return RunPlan{stage_of(o)};
    }
    void key(const KeyInput& /*key*/) override {}
    void wheel(const WheelInput& /*wheel*/) override {}
    void text(const TextInput& /*text*/) override {}

private:
    int preset_;
    PresetSettings settings_;
    int targets_;
    bool speedup_;
    bool cue_;
};

struct Played {
    std::shared_ptr<const Replay> replay;
    GameSummary summary;
};

// Игрок-бот: курсор тянется к цели, щелчок — когда цель показана, иногда
// мимо и раньше времени; у замера на цвет — после показа сигнала, иногда
// фальстарт. Замер идёт frames кадров, потом Esc, если ещё не кончился.
Played play(int preset, Ending ending, int frames, std::uint32_t bot_seed, Field field = {},
            int targets = 1, bool speedup = false, bool crouch_jump = false, bool cue = false) {
    Profile profile;
    testing::ScriptedRandom seeds;
    seeds.ints({123456, 654321});
    PresetMenu menu(preset, {.lives = 5, .ending = ending}, targets, speedup, cue);
    Flow flow(profile, seeds, menu);
    flow.set_field(field);
    // Вычет (D-75): опрос мыши 1000 Гц, вывод кадра — через кадр.
    flow.set_input_delay(polling_delay(ms(1)));
    std::optional<Nanoseconds> last_presented;
    std::mt19937 bot(bot_seed);
    std::uniform_int_distribution<int> chance(0, 99);
    std::uniform_real_distribution<double> jitter(-30.0, 30.0);

    const std::vector<Input> start{ClickInput{.position = {500, 50}, .time = kT0}};
    flow.input(start, kT0);
    Nanoseconds now = kT0;
    Vec2 cursor{400, 300};
    int game_frames = 0;
    std::optional<Nanoseconds> pending_tone;  // тон подан, забор — в следующем кадре
    for (int i = 0; i < 100'000 && flow.screen() != Screen::GameOver; ++i) {
        now += kFrame;
        std::vector<Input> in;
        std::uint8_t walk = 0;
        if (const Game* g = flow.game(); g != nullptr && flow.screen() == Screen::Game) {
            ++game_frames;
            // Целей бывает несколько (D-56): бот тянется к одной из них.
            const Target& t =
                g->targets().at(static_cast<std::size_t>(game_frames / 40) % g->targets().size());
            Vec2 goal = t.center();
            double shake = 0.1;
            bool enemy_shown = false;
            if (g->peek_stimulus()) {
                // 3D (D-58, D-61): «курсор» — взгляд, тянется к голове
                // противника, который вышел; бот ходит то вперёд, то вбок
                // (D-60).
                for (const Game::Enemy3D& e : g->enemies()) {
                    if (!e.peek.present(now)) continue;
                    const View head = view_at(head_center(e.peek.enemy_at(now)), g->spot());
                    goal = {head.yaw, head.pitch};
                    enemy_shown = e.shown.has_value();
                    break;
                }
                shake = 0.01;
                const std::array<std::uint8_t, 4> keys{kWalkForward, kWalkLeft, kWalkBack,
                                                       kWalkRight | kWalkForward};
                if (game_frames % 90 < 30)
                    walk = keys.at(static_cast<std::size_t>(game_frames / 90) % 4);
                // Присед и прыжок (D-68): присед — треть времени, прыжок —
                // нажатием раз в секунду.
                if (crouch_jump && game_frames % 120 < 40) walk |= kWalkCrouch;
                if (crouch_jump && game_frames % 60 < 2) walk |= kWalkJump;
            }
            cursor.x += (goal.x - cursor.x) * 0.3 + jitter(bot) * shake;
            cursor.y += (goal.y - cursor.y) * 0.3 + jitter(bot) * shake;
            const int roll = chance(bot);
            // Сырой ввод — до 3 мс раньше кадра, бывает и раньше прошлого кадра.
            const Nanoseconds when = now - static_cast<Nanoseconds>(roll % 4) * ms(1);
            if (g->peek_stimulus()) {
                if ((enemy_shown && roll < 12) || roll == 99)
                    in.emplace_back(ClickInput{.position = cursor, .time = when});
            } else if (g->signal_stimulus()) {
                if ((g->signal_lit(now - kFrame) && roll < 30) || roll == 99)
                    in.emplace_back(ClickInput{.position = cursor, .time = when});
            } else if (t.shown_at() && roll < 12) {
                const Vec2 aim{t.center().x + jitter(bot), t.center().y + jitter(bot)};
                const MouseButton b = button_of_color(t.color());
                in.emplace_back(ClickInput{.button = b, .position = aim, .time = when});
            }
            if (game_frames == frames)
                in.emplace_back(KeyInput{.key = Key::Escape, .time = now - ms(1)});
        }
        flow.input(in, now);
        flow.update(now, cursor, walk);
        // Замер на звук (D-85): тон — как у программы, забран через 3 мс —
        // в следующем кадре.
        if (pending_tone) flow.tone_output(*pending_tone, *pending_tone + ms(3));
        pending_tone.reset();
        if (flow.tone_due()) {
            flow.tone_played(now);
            pending_tone = now;
        }
        const Nanoseconds presented = now + ms(4) + static_cast<Nanoseconds>(i % 3) * 100'000;
        flow.frame_presented(now, presented);
        // Вывод прошлого кадра узнан в этом: монитор 144 Гц, 1125 строк.
        if (last_presented)
            flow.frame_displayed(
                now,
                {.presented_at = *last_presented,
                 .out_at = *last_presented + ms(3),
                 .scan = {.vblank = kT0, .period = kFrame, .total_rows = 1125, .active_rows = 1080},
                 .row_offset = 40.0,
                 .row_scale = 1.25});
        last_presented = presented;
    }
    EXPECT_EQ(flow.screen(), Screen::GameOver);
    Played played;
    for (const FlowEvent& e : flow.take_events())
        if (const auto* run = std::get_if<RunFinished>(&e)) {
            played.replay = run->replay;
            played.summary = run->record.summary;
        }
    return played;
}

// Проиграть запись с начала start до конца.
GameSummary replay_summary(const std::shared_ptr<const Replay>& replay, Nanoseconds start) {
    ReplayPlayer player(replay, engine_random, start);
    for (Nanoseconds t = start; !player.done(); t += kFrame)
        player.advance(t);
    return player.game().summary();
}

// Строка замера в тексте реплея — без последних fields полей.
void drop_tail(std::string& text, int fields) {
    const std::size_t from = text.find('\n', text.find('\n') + 1) + 1;
    std::size_t cut = text.find('\n', from);
    for (int i = 0; i < fields; ++i)
        cut = text.rfind(',', cut - 1);
    text.erase(cut, text.find('\n', from) - cut);
}

// Конец строки версии 9 (D-103): волна, стрейф, удержание и возврат.
constexpr int kV9Tail = 4;

// Строка замера без концов версий 9 (D-103), 7 (D-67), 6 (D-83, D-86, D-84,
// D-89) и 5 (D-75) — как у версии 4.
void drop_net_tail(std::string& text) {
    drop_tail(text, kV9Tail + 3 + 10 + 5);
}

void expect_same(const GameSummary& a, const GameSummary& b) {
    EXPECT_EQ(a.score, b.score);
    EXPECT_EQ(a.hits, b.hits);
    EXPECT_EQ(a.shots, b.shots);
    EXPECT_EQ(a.misses, b.misses);
    EXPECT_EQ(a.expired, b.expired);
    EXPECT_EQ(a.tracked, b.tracked);
    EXPECT_EQ(a.max_combo, b.max_combo);
    EXPECT_EQ(a.reactions_ms, b.reactions_ms);
    EXPECT_EQ(a.avg_net_ms, b.avg_net_ms);
    EXPECT_EQ(a.median_net_ms, b.median_net_ms);
    EXPECT_EQ(a.display_hits, b.display_hits);
    EXPECT_EQ(a.display_ms, b.display_ms);
    EXPECT_EQ(a.input_ms, b.input_ms);
    EXPECT_EQ(a.precision, b.precision);
    EXPECT_EQ(a.duration_ms, b.duration_ms);
    EXPECT_EQ(a.end, b.end);
}

TEST(ReplayTargets, ManyTargetsWithSpeedupReplaySame) {
    // Несколько целей и ускорение (D-56, D-57): реплей повторяет замер, файл
    // версии 3 хранит их.
    for (const int preset : {1, 3}) {
        const Played p = play(preset, Ending::Lives, 3000, 11U, {}, 3, true);
        ASSERT_NE(p.replay, nullptr);
        EXPECT_EQ(p.summary.options.targets, 3);
        EXPECT_TRUE(p.summary.options.speedup);
        expect_same(replay_summary(p.replay, ms(90'000)), p.summary);
        const std::optional<Replay> back = read_replay(write_replay(*p.replay));
        ASSERT_TRUE(back.has_value());
        EXPECT_EQ(back.value_or(Replay{}).run.summary.options, p.summary.options);
    }
}

TEST(ReplayWalk, WalkingAndThreeEnemiesInTheYardReplaySame) {
    // Ходьба (D-60) и три противника на площадке (D-61): реплей повторяет
    // замер, клавиши хода — в шагах кадра файла версии 4.
    // По времени: случайные выстрелы бота — фальстарты — не кончают замер.
    const Played p = play(6, Ending::Time, 3000, 13U, {}, 3);
    ASSERT_NE(p.replay, nullptr);
    EXPECT_EQ(p.summary.options.arena, Arena::Yard);
    EXPECT_EQ(p.summary.options.targets, 3);
    EXPECT_TRUE(p.summary.options.walking);
    EXPECT_GT(p.summary.hits, 0);
    const std::vector<ReplayStep>& steps = p.replay->steps;
    EXPECT_TRUE(
        std::any_of(steps.begin(), steps.end(), [](const ReplayStep& s) { return s.walk != 0; }));
    expect_same(replay_summary(p.replay, ms(90'000)), p.summary);
    const std::optional<Replay> back = read_replay(write_replay(*p.replay));
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back.value_or(Replay{}).steps, steps);
    EXPECT_EQ(back.value_or(Replay{}).run.summary.options, p.summary.options);
}

TEST(ReplayWalk, CrouchAndJumpReplaySame) {
    // Присед и прыжок (D-68): биты 16 и 32 в шаге кадра версии 6, реплей
    // повторяет замер; в реплее версии 5 таких битов нет — испорченный.
    const Played p = play(6, Ending::Time, 3000, 13U, {}, 1, false, true);
    ASSERT_NE(p.replay, nullptr);
    const std::vector<ReplayStep>& steps = p.replay->steps;
    EXPECT_TRUE(std::any_of(steps.begin(), steps.end(),
                            [](const ReplayStep& s) { return (s.walk & kWalkCrouch) != 0; }));
    EXPECT_TRUE(std::any_of(steps.begin(), steps.end(),
                            [](const ReplayStep& s) { return (s.walk & kWalkJump) != 0; }));
    EXPECT_GT(p.summary.hits, 0);
    expect_same(replay_summary(p.replay, ms(90'000)), p.summary);
    const std::string text = write_replay(*p.replay);
    const std::optional<Replay> back = read_replay(text);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back.value_or(Replay{}).steps, steps);
    std::string v5 = text;
    v5.replace(0, kReplayVersionLine.size() + 1 + kRunsHeader.size(),
               std::string(kReplayVersionLineV5) + "\n" + std::string(kRunsHeaderV5));
    drop_tail(v5, 10);
    EXPECT_FALSE(read_replay(v5));
}

TEST(ReplayWalk, WalkIgnoredWithoutWalking) {
    // Без ходьбы (D-60) клавиши хода игрока не двигают.
    MeasureOptions o = preset_options(5, {});
    o.walking = false;
    testing::ScriptedRandom rng;
    Game g(o, rng, kT0);
    g.update(kT0 + ms(500), {}, kWalkForward | kWalkCrouch | kWalkJump);
    EXPECT_EQ(g.spot(), Spot{}) << "и присед с прыжком (D-68) — тоже";
    EXPECT_EQ(g.stance(), Stance{});
    o.walking = true;
    Game walking(o, rng, kT0);
    walking.update(kT0 + ms(500), {}, kWalkForward);
    EXPECT_NEAR(walking.spot().z, kWalkSpeed / 2, 1e-9);
}

TEST(ReplayWalk, VersionThreePeekReplayIsDoorwayWithWalking) {
    // Реплей 3D версии 3 (без опций 3D и клавиш хода) — проход; ходьба — как
    // в наборе: игрок в нём стоял, замер повторяется (D-61).
    const Played p = play(5, Ending::Lives, 1500, 3U);
    ASSERT_NE(p.replay, nullptr);
    Replay still = *p.replay;
    for (ReplayStep& s : still.steps)
        s.walk = 0;
    std::string text = write_replay(still);
    const std::string head =
        std::string(kReplayVersionLine) + "\n" + std::string(kRunsHeader) + "\n";
    ASSERT_TRUE(text.starts_with(head));
    text.replace(0, head.size(),
                 std::string(kReplayVersionLineV3) + "\n" + std::string(kRunsHeaderV3) + "\n");
    drop_net_tail(text);
    // Шагов вывода кадра в версии 3 нет (D-75).
    for (std::size_t d = text.find("\nd,"); d != std::string::npos; d = text.find("\nd,"))
        text.erase(d, text.find('\n', d + 1) - d);
    const std::size_t at = text.find(",doorway,any,1\n");
    ASSERT_NE(at, std::string::npos);
    text.erase(at, std::string_view(",doorway,any,1").size());
    const std::optional<Replay> read = read_replay(text);
    ASSERT_TRUE(read.has_value());
    const MeasureOptions o = read.value_or(Replay{}).run.summary.options;
    EXPECT_EQ(o.arena, Arena::Doorway);
    EXPECT_EQ(o.range, Range::Any);
    EXPECT_TRUE(o.walking);
    MeasureOptions preset = preset_options(5, {});
    preset.lives = 5;
    EXPECT_EQ(options_key(o), options_key(preset)) << "набор прежних замеров — тот же";
}

class ReplayOfPreset : public ::testing::TestWithParam<int> {};

TEST_P(ReplayOfPreset, SameInputSameRun) {
    for (const Ending ending : {Ending::Lives, Ending::Time}) {
        const Played p = play(GetParam(), ending, 1500, 7U + static_cast<unsigned>(GetParam()));
        ASSERT_NE(p.replay, nullptr);
        // Стрейф (D-103) — заход за 3 с, без выстрелов.
        EXPECT_GT(p.summary.shots + p.summary.tracked * 4, 3) << "бот сыграл";
        EXPECT_EQ(p.replay->run.summary.seed, p.summary.seed);
        // Другое начало на часах — тот же замер: логика считает разности.
        expect_same(replay_summary(p.replay, ms(77'777)), p.summary);
        // И после файла.
        const std::optional<Replay> read = read_replay(write_replay(*p.replay));
        ASSERT_TRUE(read.has_value());
        expect_same(replay_summary(std::make_shared<const Replay>(read.value_or(Replay{})), kT0),
                    p.summary);
    }
}

INSTANTIATE_TEST_SUITE_P(AllPresets, ReplayOfPreset, ::testing::Range(0, kPresetCount));

TEST(ReplayField, BigFieldIsRecordedAndReplayedOnIt) {
    // Поле окна во весь экран (D-52): реплей — на своём поле, и после файла.
    const Field big{.w = 1600, .h = 900};
    for (const int preset : {1, 3}) {  // «Классика» и «Слежение»
        const Played p = play(preset, Ending::Lives, 1500, 11U, big);
        ASSERT_NE(p.replay, nullptr);
        EXPECT_EQ(p.summary.field, big);
        EXPECT_EQ(p.replay->run.summary.field, big);
        const std::optional<Replay> read = read_replay(write_replay(*p.replay));
        ASSERT_TRUE(read.has_value());
        EXPECT_EQ(read.value_or(Replay{}).run.summary.field, big);
        const GameSummary again =
            replay_summary(std::make_shared<const Replay>(read.value_or(Replay{})), kT0);
        expect_same(again, p.summary);
        EXPECT_EQ(again.field, big);
    }
}

TEST(ReplayField, VersionOneFileIsOn800x600) {
    const Played p = play(1, Ending::Lives, 300, 5U);
    ASSERT_NE(p.replay, nullptr);
    std::string text = write_replay(*p.replay);
    // Файл версии 1: своя первая строка, заголовок и строка замера без поля.
    const std::string head =
        std::string(kReplayVersionLine) + "\n" + std::string(kRunsHeader) + "\n";
    ASSERT_TRUE(text.starts_with(head));
    text.replace(0, head.size(),
                 std::string(kReplayVersionLineV1) + "\n" + std::string(kRunsHeaderV1) + "\n");
    drop_net_tail(text);
    for (std::size_t d = text.find("\nd,"); d != std::string::npos; d = text.find("\nd,"))
        text.erase(d, text.find('\n', d + 1) - d);
    const std::size_t field_at = text.find(",800,600,1,0,doorway,any,1\n");
    ASSERT_NE(field_at, std::string::npos);
    text.erase(field_at, std::string_view(",800,600,1,0,doorway,any,1").size());
    const std::optional<Replay> read = read_replay(text);
    ASSERT_TRUE(read.has_value());
    EXPECT_EQ(read.value_or(Replay{}).run.summary.field, Field{});
    // Версия 1 с заголовком версии 2 — не тот формат.
    text.replace(0, std::string(kReplayVersionLineV1).size(), kReplayVersionLine);
    EXPECT_FALSE(read_replay(text));
}

TEST(ReplayFile, RoundTrip) {
    Replay r;
    r.run.when = {.year = 2026, .month = 10, .day = 16, .hour = 18, .minute = 5, .second = 9};
    r.run.summary.options = preset_options(3, {});
    r.run.summary.seed = 18'446'744'073'709'551'000ULL;
    r.run.summary.score = 42;
    r.steps = {
        {.kind = ReplayStepKind::Shown, .at = 0, .time = 4'000'123, .point = {}},
        {.kind = ReplayStepKind::Click,
         .at = 6'944'444,
         .time = -1'500'000,
         .point = {123.456789012345, 0.1},
         .button = MouseButton::Right},
        {.kind = ReplayStepKind::Update, .at = 6'944'444, .time = 6'944'444, .point = {1.0 / 3, 2}},
        {.kind = ReplayStepKind::Update,
         .at = 7'000'000,
         .time = 7'000'000,
         .point = {-12.5, 3},
         .walk = kWalkForward | kWalkLeft},
        {.kind = ReplayStepKind::Displayed, .at = 7'000'000, .time = 4'000'123, .point = {}},
        {.kind = ReplayStepKind::Finish,
         .at = 13'888'888,
         .time = 13'000'000,
         .point = {},
         .button = MouseButton::Left,
         .reason = EndReason::GaveUp},
    };
    // Вывод кадра (D-75): обновление-отсчёт — до начала замера.
    r.displays = {{.presented = 4'000'123,
                   .out = 6'000'000,
                   .vblank = -2'000'000,
                   .period = 6'944'444,
                   .total_rows = 1125,
                   .active_rows = 1080,
                   .row_offset = 40.5,
                   .row_scale = 1.0 / 3}};
    const std::string text = write_replay(r, "\r\n");
    EXPECT_TRUE(text.starts_with(std::string(kReplayVersionLine) + "\r\n"));
    const Replay back = read_replay(text).value_or(Replay{});
    EXPECT_EQ(back.steps, r.steps) << "вещественные — точно, отрицательное время — как было";
    EXPECT_EQ(back.displays, r.displays);
    EXPECT_EQ(run_line(back.run), run_line(r.run));
    // Реплей версии 5 — строка замера без пустых проб и подсказки (D-83,
    // D-86), шаги вывода кадра те же.
    std::string v5 = text;
    v5.replace(0, kReplayVersionLine.size() + 2 + kRunsHeader.size(),
               std::string(kReplayVersionLineV5) + "\r\n" + std::string(kRunsHeaderV5));
    drop_tail(v5, kV9Tail + 3 + 10);
    const std::optional<Replay> five = read_replay(v5);
    ASSERT_TRUE(five.has_value());
    EXPECT_EQ(five.value_or(Replay{}).displays, r.displays);
    EXPECT_FALSE(five.value_or(Replay{}).run.summary.options.catch_trials);
    EXPECT_FALSE(five.value_or(Replay{}).run.summary.options.cue);
    // Шаг вывода в реплее версии 4 — не тот формат; вывод раньше показа —
    // испорченная строка.
    std::string v4 = text;
    v4.replace(0, kReplayVersionLine.size(), kReplayVersionLineV4);
    EXPECT_FALSE(read_replay(v4));
    std::string early = text;
    early.replace(early.find(",6000000,"), 9, ",4000000,");
    EXPECT_FALSE(read_replay(early));
}

TEST(ReplayFile, VersionSixReadsAsSeven) {
    // Версия 7 (D-66, D-67) — те же шаги, строка замера — с префайром:
    // файл версии 6 читается, как был.
    const Played p = play(5, Ending::Lives, 1500, 11U);
    ASSERT_NE(p.replay, nullptr);
    std::string text = write_replay(*p.replay);
    const std::string head =
        std::string(kReplayVersionLine) + "\n" + std::string(kRunsHeader) + "\n";
    ASSERT_TRUE(text.starts_with(head));
    text.replace(0, head.size(),
                 std::string(kReplayVersionLineV6) + "\n" + std::string(kRunsHeaderV6) + "\n");
    drop_tail(text, kV9Tail + 3);
    const std::optional<Replay> read = read_replay(text);
    ASSERT_TRUE(read.has_value());
    expect_same(replay_summary(std::make_shared<const Replay>(read.value_or(Replay{})), kT0),
                p.summary);
}

TEST(ReplayFile, VersionsSevenAndEightReadAsNine) {
    // Версии 7 и 8 (D-86) — те же шаги, строка замера — без волны и стрейфа
    // (D-103): файл читается, как был.
    const Played p = play(9, Ending::Lives, 1500, 11U);
    ASSERT_NE(p.replay, nullptr);
    const std::string text = write_replay(*p.replay);
    const std::string head =
        std::string(kReplayVersionLine) + "\n" + std::string(kRunsHeader) + "\n";
    ASSERT_TRUE(text.starts_with(head));
    for (const std::string_view version : {kReplayVersionLineV7, kReplayVersionLineV8}) {
        std::string old = text;
        old.replace(0, head.size(),
                    std::string(version) + "\n" + std::string(kRunsHeaderV8) + "\n");
        drop_tail(old, kV9Tail);
        const std::optional<Replay> read = read_replay(old);
        ASSERT_TRUE(read.has_value()) << version;
        expect_same(replay_summary(std::make_shared<const Replay>(read.value_or(Replay{})), kT0),
                    p.summary);
    }
}

TEST(ReplayCue, PeekCuesReplaySame) {
    // Признаки 3D (D-86): их шаги генератора — в реплее те же; ложные
    // признаки, выстрелы после них и угол наводки — как в замере.
    const Played p = play(5, Ending::Time, 6000, 17U, {}, 1, false, false, true);
    ASSERT_NE(p.replay, nullptr);
    EXPECT_TRUE(p.summary.options.cue);
    EXPECT_GT(p.summary.cue_false, 0);
    EXPECT_GT(p.summary.hits, 0);
    const GameSummary back = replay_summary(p.replay, ms(90'000));
    expect_same(back, p.summary);
    EXPECT_EQ(back.cue_false, p.summary.cue_false);
    EXPECT_EQ(back.cue_false_clicks, p.summary.cue_false_clicks);
    EXPECT_DOUBLE_EQ(back.aim_angle_deg, p.summary.aim_angle_deg);
    const std::optional<Replay> file = read_replay(write_replay(*p.replay));
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(file.value_or(Replay{}).run.summary.options, p.summary.options);
}

TEST(ReplayWave, WavesReplaySame) {
    // Волна (D-103): выходы разом и время на противника — в реплее те же.
    const Played p = play(11, Ending::Time, 6000, 19U, {}, 3);
    ASSERT_NE(p.replay, nullptr);
    EXPECT_TRUE(p.summary.options.wave);
    EXPECT_EQ(p.summary.options.targets, 3);
    EXPECT_GT(p.summary.hits, 0);
    expect_same(replay_summary(p.replay, ms(90'000)), p.summary);
    const std::optional<Replay> file = read_replay(write_replay(*p.replay));
    ASSERT_TRUE(file.has_value());
    EXPECT_EQ(file.value_or(Replay{}).run.summary.options, p.summary.options);
}

TEST(ReplayFile, ToneStepsOnlyInVersionSix) {
    // Шаги тона (D-85): подача и забор, вывод — не раньше подачи.
    Replay r;
    r.run.summary.options = preset_options(7, {});
    r.steps = {{.kind = ReplayStepKind::Tone, .at = 10, .time = 12, .point = {}},
               {.kind = ReplayStepKind::ToneOut, .at = 20, .time = 12, .point = {}, .until = 30}};
    const std::string text = write_replay(r);
    EXPECT_NE(text.find("\na,10,12\n"), std::string::npos) << text;
    EXPECT_NE(text.find("\no,20,12,30\n"), std::string::npos) << text;
    EXPECT_EQ(read_replay(text).value_or(Replay{}).steps, r.steps);
    EXPECT_FALSE(read_replay(text + "o,40,12,11\n")) << "вывод раньше подачи";
    std::string v5 = text;
    v5.replace(0, kReplayVersionLine.size() + 1 + kRunsHeader.size(),
               std::string(kReplayVersionLineV5) + "\n" + std::string(kRunsHeaderV5));
    drop_tail(v5, 3 + 10);
    EXPECT_FALSE(read_replay(v5)) << "в версии 5 звука нет";
}

TEST(ReplayFile, BrokenLineRejectsReplay) {
    Replay r;
    r.run.summary.options = preset_options(1, {});
    r.steps = {{.kind = ReplayStepKind::Update, .at = 1, .time = 1, .point = {2, 3}}};
    const std::string text = write_replay(r);
    ASSERT_TRUE(read_replay(text));
    EXPECT_FALSE(read_replay(text + "u,5,x,1\n")) << "с пропуском шаг замер не повторит";
    EXPECT_FALSE(read_replay(text + "c,5,4,left,1\n"));
    EXPECT_FALSE(read_replay(text + "e,5,4,nope\n"));
    EXPECT_FALSE(read_replay(text + "u,5,1,1,64\n")) << "клавиш хода, приседа и прыжка — шесть";
    EXPECT_FALSE(read_replay(text + "u,5,1,1,0\n")) << "без клавиш — четыре поля";
    EXPECT_FALSE(read_replay("# DP AIM Trainer replay v2\n"));
    EXPECT_FALSE(read_replay(""));
}

TEST(ReplayFile, NamesByProfileAndCombo) {
    EXPECT_EQ(replay_file_name(1, preset_options(0, {})), "profile1_screen_time=60.replay");
    EXPECT_EQ(replay_file_name(2, preset_options(1, {})),
              "profile2_target_click_left_still_grow_bombs_size=40_life=1000_lives=15.replay");
    EXPECT_TRUE(is_replay_file("profile3_screen_time=60.replay"));
    EXPECT_FALSE(is_replay_file("profile_screen.replay"));
    EXPECT_FALSE(is_replay_file("profileX_screen.replay"));
    EXPECT_FALSE(is_replay_file("profile1_runs.csv"));
}

TEST(ReplayScreen, PlaysWithoutRecordingAndEscGoesBack) {
    const Played p = play(1, Ending::Lives, 600, 3U);
    ASSERT_NE(p.replay, nullptr);
    Profile profile;
    testing::ScriptedRandom seeds;
    PresetMenu menu(1);
    Flow flow(profile, seeds, menu);
    flow.start_replay(p.replay, kT0);
    ASSERT_EQ(flow.screen(), Screen::Replay);
    ASSERT_NE(flow.replay(), nullptr);
    ASSERT_NE(flow.game(), nullptr);
    // Щелчки реплей не читает; события замера — эффектам.
    const std::vector<Input> click{ClickInput{.position = {400, 300}, .time = kT0 + ms(5)}};
    flow.input(click, kT0 + ms(5));
    int game_events = 0;
    for (Nanoseconds t = kT0; !flow.replay()->done(); t += kFrame) {
        flow.update(t, {});
        for (const FlowEvent& e : flow.take_events()) {
            game_events += std::holds_alternative<GameEvent>(e) ? 1 : 0;
            EXPECT_FALSE(std::holds_alternative<RunFinished>(e));
            EXPECT_FALSE(std::holds_alternative<AchievementUnlocked>(e));
        }
    }
    EXPECT_GT(game_events, 0);
    expect_same(flow.game()->summary(), p.summary);
    EXPECT_TRUE(profile.runs.empty()) << "реплей в историю не пишется";
    const std::vector<Input> esc{KeyInput{.key = Key::Escape, .time = kT0 + ms(100'000)}};
    flow.input(esc, kT0 + ms(100'000));
    EXPECT_EQ(flow.screen(), Screen::Menu);
    EXPECT_EQ(flow.replay(), nullptr);
}

TEST(ReplayScreen, OnlyFromMenu) {
    const Played p = play(0, Ending::Time, 300, 5U);
    Profile profile;
    testing::ScriptedRandom seeds;
    PresetMenu menu(1);
    Flow flow(profile, seeds, menu);
    const std::vector<Input> start{ClickInput{.position = {500, 50}, .time = kT0}};
    flow.input(start, kT0);
    ASSERT_EQ(flow.screen(), Screen::Countdown);
    flow.start_replay(p.replay, kT0 + ms(10));
    EXPECT_EQ(flow.screen(), Screen::Countdown);
}

TEST(ReplayRecording, OffInSettingsMeansNoReplay) {
    Profile profile;
    profile.settings.replays = false;  // D-45
    testing::ScriptedRandom seeds;
    PresetMenu menu(1);
    Flow flow(profile, seeds, menu);
    const std::vector<Input> start{ClickInput{.position = {500, 50}, .time = kT0}};
    flow.input(start, kT0);
    flow.update(kT0 + kCountdown, {});
    flow.update(kT0 + kCountdown + kFrame, {});
    const std::vector<Input> esc{KeyInput{.key = Key::Escape, .time = kT0 + kCountdown + ms(10)}};
    flow.input(esc, kT0 + kCountdown + ms(10));
    int finished = 0;
    for (const FlowEvent& e : flow.take_events())
        if (const auto* run = std::get_if<RunFinished>(&e)) {
            ++finished;
            EXPECT_EQ(run->replay, nullptr);
        }
    EXPECT_EQ(finished, 1) << "замер записан в историю, реплея нет";
}

TEST(ReplayRecording, RestartDropsRecording) {
    Profile profile;
    testing::ScriptedRandom seeds;
    PresetMenu menu(1);
    Flow flow(profile, seeds, menu);
    const std::vector<Input> start{ClickInput{.position = {500, 50}, .time = kT0}};
    flow.input(start, kT0);
    flow.update(kT0 + kCountdown, {});
    flow.update(kT0 + kCountdown + kFrame, {});
    const std::vector<Input> restart{KeyInput{.key = Key::R, .time = kT0 + kCountdown + ms(20)}};
    flow.input(restart, kT0 + kCountdown + ms(20));
    const Nanoseconds second = kT0 + kCountdown + ms(20) + kCountdown;
    flow.update(second, {});
    flow.update(second + kFrame, {40, 50});
    const std::vector<Input> esc{KeyInput{.key = Key::Escape, .time = second + ms(10)}};
    flow.input(esc, second + ms(10));
    std::shared_ptr<const Replay> replay;
    for (const FlowEvent& e : flow.take_events())
        if (const auto* run = std::get_if<RunFinished>(&e)) replay = run->replay;
    ASSERT_NE(replay, nullptr);
    ASSERT_EQ(replay->steps.size(), 2U) << "только шаги второго замера";
    EXPECT_EQ(replay->steps[0].kind, ReplayStepKind::Update);
    EXPECT_EQ(replay->steps[0].at, static_cast<std::int64_t>(kFrame));
    EXPECT_EQ(replay->steps[0].point.x, 40);
    EXPECT_EQ(replay->steps[1].kind, ReplayStepKind::Finish);
    EXPECT_EQ(replay->steps[1].reason, EndReason::GaveUp);
}

}  // namespace
}  // namespace aim::core
