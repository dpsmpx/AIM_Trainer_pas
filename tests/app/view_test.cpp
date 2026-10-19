// Окно любого размера — логические 800×600 в масштабе с полями (D-50): мышь —
// в логические точки, поля — цветом очистки кадра, текст — в пикселях экрана
// при новом масштабе. Окно без экрана, рендер software — как в
// tests/app/screens_test.cpp.

#include "app/view.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>

#include "app/canvas.h"
#include "app/text.h"
#include "core/palette.h"

namespace aim::app {
namespace {

constexpr core::Rgba kRed{200, 0, 0, 255};
constexpr core::Rgba kWhite{255, 255, 255, 255};
constexpr core::Rgba kBlack{0, 0, 0, 255};

struct Box {
    int x1 = 0;
    int y1 = 0;
    int x2 = -1;  ///< включительно; меньше x1 — рамки нет
    int y2 = -1;
    [[nodiscard]] int w() const { return x2 - x1 + 1; }
    [[nodiscard]] int h() const { return y2 - y1 + 1; }
};

core::Rgba pixel(SDL_Surface* s, int x, int y) {
    Uint8 r = 0;
    Uint8 g = 0;
    Uint8 b = 0;
    Uint8 a = 0;
    SDL_ReadSurfacePixel(s, x, y, &r, &g, &b, &a);
    return {r, g, b, 255};
}

// Рамка светлых пикселей — знаки белого текста на чёрном.
Box ink(SDL_Surface* s) {
    Box box{.x1 = s->w, .y1 = s->h};
    for (int y = 0; y < s->h; ++y) {
        for (int x = 0; x < s->w; ++x) {
            if (pixel(s, x, y).r < 128) continue;
            box.x1 = std::min(box.x1, x);
            box.y1 = std::min(box.y1, y);
            box.x2 = std::max(box.x2, x);
            box.y2 = std::max(box.y2, y);
        }
    }
    return box;
}

class ViewTest : public ::testing::Test {
protected:
    void SetUp() override {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
        ASSERT_TRUE(SDL_Init(SDL_INIT_VIDEO)) << SDL_GetError();
        ASSERT_TRUE(SDL_CreateWindowAndRenderer("view_test", 800, 600, SDL_WINDOW_RESIZABLE,
                                                &window_, &renderer_))
            << SDL_GetError();
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        std::string problem;
        text_ = Text::open(renderer_, problem);
        ASSERT_NE(text_, nullptr) << problem;
        fit_view(renderer_, *text_);
    }
    void TearDown() override {
        text_.reset();
        if (renderer_ != nullptr) SDL_DestroyRenderer(renderer_);
        if (window_ != nullptr) SDL_DestroyWindow(window_);
        SDL_Quit();
    }

    /// Окно w×h пикселей и раскладка по нему — как по событию смены размера.
    void resize(int w, int h) {
        ASSERT_TRUE(SDL_SetWindowSize(window_, w, h)) << SDL_GetError();
        SDL_SyncWindow(window_);
        SDL_PumpEvents();
        fit_view(renderer_, *text_);
        int ow = 0;
        int oh = 0;
        ASSERT_TRUE(SDL_GetRenderOutputSize(renderer_, &ow, &oh));
        ASSERT_EQ(ow, w);
        ASSERT_EQ(oh, h);
    }

    /// Кадр всего окна, с полями: на время чтения — без логических 800×600.
    std::unique_ptr<SDL_Surface, decltype(&SDL_DestroySurface)> read_window() {
        SDL_SetRenderLogicalPresentation(renderer_, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);
        SDL_Surface* s = SDL_RenderReadPixels(renderer_, nullptr);
        fit_view(renderer_, *text_);
        return {s, SDL_DestroySurface};
    }

    [[nodiscard]] SDL_FPoint to_view(float x, float y) const {
        SDL_FPoint p{};
        SDL_RenderCoordinatesFromWindow(renderer_, x, y, &p.x, &p.y);
        return p;
    }

    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    std::unique_ptr<Text> text_;
};

TEST_F(ViewTest, WiderWindowGetsSideBarsAndMouseStaysInField) {
    resize(1000, 600);
    EXPECT_FLOAT_EQ(view_scale(renderer_).x, 1.0F);
    EXPECT_FLOAT_EQ(view_scale(renderer_).y, 1.0F);
    // Поле — посередине, поля по 100 пикселей.
    EXPECT_FLOAT_EQ(to_view(100, 0).x, 0.0F);
    EXPECT_FLOAT_EQ(to_view(900, 600).x, 800.0F);
    EXPECT_FLOAT_EQ(to_view(900, 600).y, 600.0F);
    // Щелчок по полю окна — вне поля замера.
    EXPECT_LT(to_view(50, 300).x, 0.0F);
    EXPECT_GT(to_view(950, 300).x, 800.0F);
}

TEST_F(ViewTest, BiggerWindowScalesFieldAndMouse) {
    resize(1600, 1200);
    EXPECT_FLOAT_EQ(view_scale(renderer_).x, 2.0F);
    EXPECT_FLOAT_EQ(view_scale(renderer_).y, 2.0F);
    EXPECT_FLOAT_EQ(to_view(800, 600).x, 400.0F);
    EXPECT_FLOAT_EQ(to_view(800, 600).y, 300.0F);
}

TEST_F(ViewTest, ClearFillsBarsAndFiguresStayInField) {
    resize(1400, 900);  // масштаб 1,5; поля слева и справа — по 100 пикселей
    EXPECT_FLOAT_EQ(view_scale(renderer_).y, 1.5F);
    Canvas c(renderer_, *text_);
    c.clear(kRed);
    c.fill_rect(0, 0, 10, 10, kWhite);
    const auto s = read_window();
    ASSERT_NE(s, nullptr) << SDL_GetError();
    ASSERT_EQ(s->w, 1400);
    // Поля — цветом очистки: смена цвета окна в замере на цвет — во всё окно.
    EXPECT_EQ(pixel(s.get(), 50, 450), kRed);
    EXPECT_EQ(pixel(s.get(), 1350, 450), kRed);
    // Логическое (0, 0)–(10, 10) — пиксели 100…114 после поля.
    EXPECT_EQ(pixel(s.get(), 99, 5), kRed);
    EXPECT_EQ(pixel(s.get(), 100, 0), kWhite);
    EXPECT_EQ(pixel(s.get(), 114, 14), kWhite);
    EXPECT_EQ(pixel(s.get(), 115, 5), kRed);
}

TEST_F(ViewTest, TextIsRedrawnAtNewScaleInsideField) {
    const auto draw = [&] {
        Canvas c(renderer_, *text_);
        c.clear(kBlack);
        text_->out(100, 100, "ШЖШ", Font{.size = 14}, kWhite);
    };
    draw();
    const auto before = read_window();
    ASSERT_NE(before, nullptr) << SDL_GetError();
    const Box b1 = ink(before.get());
    ASSERT_GE(b1.w(), 10);
    // Та же надпись — из кэша надписей; после смены масштаба — новыми
    // знаками, крупнее в 1,5 раза, а не прежними, растянутыми.
    resize(1400, 900);
    draw();
    const auto after = read_window();
    ASSERT_NE(after, nullptr) << SDL_GetError();
    const Box b2 = ink(after.get());
    EXPECT_NEAR(b2.x1, 100 + 1.5 * b1.x1, 2.0);
    EXPECT_NEAR(b2.y1, 1.5 * b1.y1, 2.0);
    EXPECT_NEAR(b2.w(), 1.5 * b1.w(), 3.0);
    EXPECT_NEAR(b2.h(), 1.5 * b1.h(), 3.0);
}

TEST_F(ViewTest, TextDrawsAfterDeviceReset) {
    // Сброс устройства (Direct3D, §10): движок текста и надписи — заново;
    // надпись из прежнего кэша рисуется новыми знаками на том же месте.
    const auto draw = [&] {
        Canvas c(renderer_, *text_);
        c.clear(kBlack);
        text_->out(100, 100, "ШЖШ", Font{.size = 14}, kWhite);
    };
    draw();
    const auto before = read_window();
    ASSERT_NE(before, nullptr) << SDL_GetError();
    std::string problem;
    ASSERT_TRUE(text_->reset_device(problem)) << problem;
    draw();
    const auto after = read_window();
    ASSERT_NE(after, nullptr) << SDL_GetError();
    const Box b1 = ink(before.get());
    const Box b2 = ink(after.get());
    ASSERT_GE(b1.w(), 10);
    EXPECT_EQ(b2.x1, b1.x1);
    EXPECT_EQ(b2.y1, b1.y1);
    EXPECT_EQ(b2.w(), b1.w());
    EXPECT_EQ(b2.h(), b1.h());
}

// Окна разного размера: масштаб 1,25 (Windows 125 %), 1,28 (1024×768),
// 1,5, 1,75 и 2 — нарисованная строка не шире своей меры в масштабе: раскладка
// и проверка «помещается» верны при любом масштабе (D-43, D-50).
class ViewScaleTest : public ViewTest, public ::testing::WithParamInterface<int> {};

TEST_P(ViewScaleTest, DrawnTextFitsItsMeasure) {
    const int width = GetParam();
    resize(width, width * 3 / 4);
    const float scale = view_scale(renderer_).x;
    for (const Family family : {Family::Condensed, Family::Mono}) {
        text_->set_family(family);
        for (const Weight weight : {Weight::Normal, Weight::Bold}) {
            for (const char* s : {"Замеров набора: ", "Настройки", "Профиль 1", "Эффекты: ON",
                                  "Реакция на цвет", "Точность попадания: 99.9%"}) {
                const Font font{.size = 14, .weight = weight};
                Canvas c(renderer_, *text_);
                c.clear(kBlack);
                text_->out(10, 10, s, font, kWhite);
                const auto shot = read_window();
                ASSERT_NE(shot, nullptr) << SDL_GetError();
                const Box box = ink(shot.get());
                const float right = (10.0F + static_cast<float>(text_->measure(s, font))) * scale;
                EXPECT_LE(static_cast<float>(box.x2 + 1), right + 1.0F)
                    << s << " при масштабе " << scale;
            }
        }
    }
}

INSTANTIATE_TEST_SUITE_P(Windows, ViewScaleTest, ::testing::Values(1000, 1024, 1200, 1400, 1600));

}  // namespace
}  // namespace aim::app
