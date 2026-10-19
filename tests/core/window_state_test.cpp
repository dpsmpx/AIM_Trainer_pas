// Место окна при запуске (D-53): записанное — если его верх виден на одном
// из мониторов; не больше рабочей области монитора и не меньше наименьшего.

#include "core/window_state.h"

#include <gtest/gtest.h>

#include <array>
#include <optional>

#include "core/screen.h"

namespace aim::core {
namespace {

// Главный 1920×1040 (без панели задач) и второй — слева, 1280×984.
constexpr std::array<Area, 2> kDisplays{
    {{.x = 0, .y = 0, .w = 1920, .h = 1040}, {.x = -1280, .y = 0, .w = 1280, .h = 984}}};

TEST(PlaceWindow, VisibleWindowStaysWhereItWas) {
    const Area saved{.x = 100, .y = 80, .w = 1000, .h = 700};
    EXPECT_EQ(place_window(saved, kDisplays, 400, 300), saved);
    const Area left{.x = -1200, .y = 50, .w = 800, .h = 600};
    EXPECT_EQ(place_window(left, kDisplays, 400, 300), left) << "на втором мониторе";
}

TEST(PlaceWindow, WindowOffEveryDisplayGoesToTheMainCentre) {
    // Второй монитор отключён: окно было на нём — по центру главного, того
    // же размера (D-53).
    const std::array<Area, 1> one{kDisplays[0]};
    EXPECT_EQ(place_window({.x = -1200, .y = 50, .w = 800, .h = 600}, one, 400, 300),
              (Area{.x = 560, .y = 220, .w = 800, .h = 600}));
    // Верх ниже экрана — тянуть не за что: тоже по центру главного, размер —
    // не больше рабочей области.
    EXPECT_EQ(place_window({.x = 100, .y = 1030, .w = 2400, .h = 600}, kDisplays, 400, 300),
              (Area{.x = 0, .y = 220, .w = 1920, .h = 600}));
    // Записано пустое или мониторов нет — окно как при первом запуске.
    EXPECT_EQ(place_window({.x = 100, .y = 80, .w = 0, .h = 600}, kDisplays, 400, 300),
              std::nullopt);
    EXPECT_EQ(place_window({.x = 100, .y = 80, .w = 800, .h = 600}, {}, 400, 300), std::nullopt);
}

TEST(PlaceWindow, TitleBarStaysOnTheDisplay) {
    // Окно выше рабочей области: с рамкой (заголовок 31, края 8) — по ней,
    // заголовок не уходит за верх монитора.
    const Borders frame{.top = 31, .left = 8, .bottom = 8, .right = 8};
    EXPECT_EQ(place_window({.x = 50, .y = 30, .w = 1900, .h = 1050}, kDisplays, 400, 300, frame),
              (Area{.x = 12, .y = 31, .w = 1900, .h = 1001}));
    EXPECT_EQ(place_window({.x = 100, .y = 0, .w = 800, .h = 600}, kDisplays, 400, 300, frame),
              (Area{.x = 100, .y = 31, .w = 800, .h = 600}))
        << "заголовок над краем — окно ниже на высоту заголовка";
}

TEST(PlaceWindow, TooBigShrinksToDisplayAndMovesInside) {
    // Разрешение стало меньше: окно — во всю рабочую область.
    EXPECT_EQ(place_window({.x = 50, .y = 30, .w = 2500, .h = 1400}, kDisplays, 400, 300),
              (Area{.x = 0, .y = 0, .w = 1920, .h = 1040}));
    // Выступает за правый край — сдвигается внутрь.
    EXPECT_EQ(place_window({.x = 1500, .y = 30, .w = 800, .h = 600}, kDisplays, 400, 300),
              (Area{.x = 1120, .y = 30, .w = 800, .h = 600}));
}

TEST(PlaceWindow, WindowAcrossTwoDisplaysStays) {
    // Мониторы рядом: окно на стыке — где было, а не на одном из них.
    constexpr std::array<Area, 2> side{
        {{.x = 0, .y = 0, .w = 1920, .h = 1040}, {.x = 1920, .y = 0, .w = 1920, .h = 1040}}};
    const Area across{.x = 1500, .y = 80, .w = 800, .h = 600};
    EXPECT_EQ(place_window(across, side, 400, 300), across);
    const Area left{.x = -200, .y = 50, .w = 800, .h = 600};
    EXPECT_EQ(place_window(left, kDisplays, 400, 300), left) << "второй — слева";
    // Один над другим: заголовок на верхнем, низ — на нижнем.
    constexpr std::array<Area, 2> stacked{
        {{.x = 0, .y = 0, .w = 1920, .h = 1040}, {.x = 0, .y = 1040, .w = 1920, .h = 1040}}};
    const Area down{.x = 100, .y = 800, .w = 800, .h = 600};
    EXPECT_EQ(place_window(down, stacked, 400, 300), down);
    // За краем, где монитора нет, — по-прежнему внутрь.
    EXPECT_EQ(place_window({.x = 3500, .y = 80, .w = 800, .h = 600}, side, 400, 300),
              (Area{.x = 3040, .y = 80, .w = 800, .h = 600}));
}

TEST(PlaceWindow, TooSmallGrowsToMinimum) {
    EXPECT_EQ(place_window({.x = 100, .y = 80, .w = 200, .h = 100}, kDisplays, 400, 300),
              (Area{.x = 100, .y = 80, .w = 400, .h = 300}));
}

TEST(FieldOf, LogicalPixelsNotBelow800x600) {
    // Поле замера по окну (D-52): пиксели окна / масштаб монитора.
    EXPECT_EQ(field_of(1920, 1080, 1.0), (Field{1920, 1080}));
    EXPECT_EQ(field_of(1920, 1080, 1.5), (Field{1280, 720}));
    EXPECT_EQ(field_of(1200, 900, 1.5), (Field{800, 600}));
    EXPECT_EQ(field_of(640, 400, 1.0), (Field{800, 600})) << "меньше — 800×600 в масштабе";
    EXPECT_EQ(field_of(1000, 500, 1.0), (Field{1000, 600}));
    EXPECT_EQ(field_of(1920, 1080, 0.0), (Field{1920, 1080})) << "масштаба нет — 1";
    EXPECT_EQ(field_of(100'000, 100'000, 1.0), (Field{kMaxFieldSide, kMaxFieldSide}));
}

}  // namespace
}  // namespace aim::core
