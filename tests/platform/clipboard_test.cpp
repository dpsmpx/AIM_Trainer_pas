// Буфер обмена (D-98, D-111): текст туда и обратно через SDL, пустой —
// очищает. Видео — драйвер offscreen: буфер — внутри программы (§10).

#include "platform/clipboard.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <string>

namespace aim::platform {
namespace {

class ClipboardTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        ASSERT_TRUE(SDL_InitSubSystem(SDL_INIT_VIDEO)) << SDL_GetError();
    }
    static void TearDownTestSuite() { SDL_QuitSubSystem(SDL_INIT_VIDEO); }
};

TEST_F(ClipboardTest, TextRoundTripsAndEmptyClears) {
    std::string error;
    const std::string code = "{\n  \"name\": \"Разминка\"\n}";
    ASSERT_TRUE(set_clipboard_text(code, error)) << error;
    EXPECT_EQ(clipboard_text(), code);
    ASSERT_TRUE(set_clipboard_text("", error)) << error;
    EXPECT_EQ(clipboard_text(), "") << "пустой — буфер очищен";
}

}  // namespace
}  // namespace aim::platform
