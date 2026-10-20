// Звук через SDL3 (platform/sound.h): тон уходит в поток и вызов не ждёт
// звука (AUD-06); тон сигнала замера на звук — с забором потоком
// устройства (D-85); шаги признака 3D — так же (D-86). Драйвер — dummy:
// устройства вывода у теста нет.

#include "platform/sound.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <optional>

namespace aim::platform {
namespace {

class SoundTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
        ASSERT_TRUE(SDL_Init(0)) << SDL_GetError();
    }
    static void TearDownTestSuite() { SDL_Quit(); }
};

TEST_F(SoundTest, BeepDoesNotWaitForTheSound) {
    Sound sound;
    ASSERT_TRUE(sound.active()) << sound.problem();
    const Uint64 start = SDL_GetTicksNS();
    sound.beep(core::kGameOverBeep);  // 220 мс звука
    const Uint64 spent = SDL_GetTicksNS() - start;
    EXPECT_LT(spent, 20'000'000U) << "вызов ждал звук";
    EXPECT_GT(sound.queued_bytes(), 0);
}

TEST_F(SoundTest, SignalToneIsPulledByTheDevice) {
    // Тон сигнала (D-85): поток устройства забирает его не раньше подачи;
    // у dummy — раз в 21 мс. Забор отдаётся один раз.
    Sound sound;
    ASSERT_TRUE(sound.active()) << sound.problem();
    const std::optional<core::Nanoseconds> put = sound.signal(core::kSignalBeep);
    ASSERT_TRUE(put.has_value());
    std::optional<Sound::Output> out;
    for (int i = 0; i < 100 && !out; ++i) {
        SDL_Delay(5);
        out = sound.take_output();
    }
    ASSERT_TRUE(out.has_value()) << "тон не забран";
    const Sound::Output got = out.value_or(Sound::Output{});
    EXPECT_EQ(got.put_at, put.value_or(0));
    EXPECT_GE(got.out_at, got.put_at);
    EXPECT_LT(got.out_at - got.put_at, 200'000'000U);
    EXPECT_FALSE(sound.take_output().has_value());
}

TEST_F(SoundTest, NewBeepReplacesQueued) {
    Sound sound;
    ASSERT_TRUE(sound.active()) << sound.problem();
    sound.beep(core::kGameOverBeep);
    sound.beep(core::kHitBeep);
    // В очереди — не больше короткого тона (стерео — два канала): длинный
    // оборван.
    EXPECT_LE(sound.queued_bytes(), 2 * 1'440 * static_cast<int>(sizeof(float)));
}

TEST_F(SoundTest, StepsAreQueuedWithoutWaiting) {
    // Шаги признака 3D (D-86) — как тон: вызов не ждёт, новый звук обрывает.
    Sound sound;
    ASSERT_TRUE(sound.active()) << sound.problem();
    const Uint64 start = SDL_GetTicksNS();
    sound.steps(-0.7);
    EXPECT_LT(SDL_GetTicksNS() - start, 20'000'000U) << "вызов ждал звук";
    EXPECT_GT(sound.queued_bytes(), 2 * 1'440 * static_cast<int>(sizeof(float)));
    sound.beep(core::kHitBeep);
    EXPECT_LE(sound.queued_bytes(), 2 * 1'440 * static_cast<int>(sizeof(float)));
}

}  // namespace
}  // namespace aim::platform
