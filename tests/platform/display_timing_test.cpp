// Вывод кадра на экран (D-75). Окна у теста нет: без рендера статистики
// кадров нет — и вывода, и вычета; программа видит это и не ждёт.

#include "platform/display_timing.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

namespace aim::platform {
namespace {

TEST(DisplayTiming, WithoutRendererNothingIsMeasured) {
    ASSERT_TRUE(SDL_Init(0)) << SDL_GetError();
    {
        DisplayTiming timing(nullptr, nullptr);
        EXPECT_FALSE(timing.active());
        EXPECT_FALSE(timing.problem().empty());
        timing.update_display();
        timing.presented(SDL_GetTicksNS(), 0.0, 1.0);
        EXPECT_TRUE(timing.poll().empty());
        EXPECT_FALSE(timing.scanout().known());
    }
    SDL_Quit();
}

}  // namespace
}  // namespace aim::platform
