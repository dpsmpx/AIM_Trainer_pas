// Место окна при запуске (D-53): записанное — если его верх виден на одном
// из мониторов; не больше рабочей области монитора и не меньше наименьшего.

#include "core/window_state.h"

#include <gtest/gtest.h>

#include <array>
#include <optional>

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

TEST(PlaceWindow, WindowOffEveryDisplayIsDropped) {
    // Второй монитор отключён: окно было на нём.
    const std::array<Area, 1> one{kDisplays[0]};
    EXPECT_EQ(place_window({.x = -1200, .y = 50, .w = 800, .h = 600}, one, 400, 300), std::nullopt);
    // Верх ниже экрана — тянуть не за что.
    EXPECT_EQ(place_window({.x = 100, .y = 1030, .w = 800, .h = 600}, kDisplays, 400, 300),
              std::nullopt);
    EXPECT_EQ(place_window({.x = 100, .y = 80, .w = 0, .h = 600}, kDisplays, 400, 300),
              std::nullopt);
    EXPECT_EQ(place_window({.x = 100, .y = 80, .w = 800, .h = 600}, {}, 400, 300), std::nullopt);
}

TEST(PlaceWindow, TooBigShrinksToDisplayAndMovesInside) {
    // Разрешение стало меньше: окно — во всю рабочую область.
    EXPECT_EQ(place_window({.x = 50, .y = 30, .w = 2500, .h = 1400}, kDisplays, 400, 300),
              (Area{.x = 0, .y = 0, .w = 1920, .h = 1040}));
    // Выступает за правый край — сдвигается внутрь.
    EXPECT_EQ(place_window({.x = 1500, .y = 30, .w = 800, .h = 600}, kDisplays, 400, 300),
              (Area{.x = 1120, .y = 30, .w = 800, .h = 600}));
}

TEST(PlaceWindow, TooSmallGrowsToMinimum) {
    EXPECT_EQ(place_window({.x = 100, .y = 80, .w = 200, .h = 100}, kDisplays, 400, 300),
              (Area{.x = 100, .y = 80, .w = 400, .h = 300}));
}

}  // namespace
}  // namespace aim::core
