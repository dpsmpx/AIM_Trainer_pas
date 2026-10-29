// Раскладка окон «Конструктора» (D-110): столбцы и окна по долям с
// минимумами, свёрнутые — ярлыками, разделители тянутся, раскладка — в
// aim_trainer.ini и обратно.

#include "core/dock.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/profile_file.h"

namespace aim::core {
namespace {

// Ширина подписи — 4 px на байт: проверке хватает.
const Measure kMeasure = [](std::string_view s) { return static_cast<int>(s.size()) * 4; };
constexpr Rect kArea{0, 20, 800, 600};

const DockPane* pane(const DockView& v, DockWindow w) {
    const auto it = std::ranges::find(v.panes, w, &DockPane::window);
    return it == v.panes.end() ? nullptr : &*it;
}

Vec2 center(const Rect& r) {
    return {.x = (r.x1 + r.x2) / 2.0, .y = (r.y1 + r.y2) / 2.0};
}

int width(const Rect& r) {
    return r.x2 - r.x1;
}
int height(const Rect& r) {
    return r.y2 - r.y1;
}

TEST(Dock, DefaultLayoutFillsTheArea) {
    const Dock dock;
    const DockView v = dock.view(kArea, kMeasure);
    ASSERT_EQ(v.panes.size(), static_cast<std::size_t>(kDockWindows));
    EXPECT_TRUE(v.labels.empty());
    EXPECT_EQ(v.splitters.size(), 7U) << "два между столбцами, пять — между окнами";
    // Столбцы — по долям 24/38/38 во всю ширину; окна — во всю высоту.
    EXPECT_EQ(pane(v, DockWindow::Scenarios)->frame.x1, 0);
    EXPECT_EQ(pane(v, DockWindow::Code)->frame.x2, 800);
    EXPECT_NEAR(width(pane(v, DockWindow::Scenarios)->frame), 190, 1);
    EXPECT_EQ(pane(v, DockWindow::Options)->frame.x1,
              pane(v, DockWindow::Scenarios)->frame.x2 + kDockGap);
    for (const DockWindow top : {DockWindow::Scenarios, DockWindow::Options, DockWindow::Code})
        EXPECT_EQ(pane(v, top)->frame.y1, 20);
    for (const DockWindow bottom : {DockWindow::Presets, DockWindow::About, DockWindow::Ai})
        EXPECT_EQ(pane(v, bottom)->frame.y2, 600);
    EXPECT_EQ(pane(v, DockWindow::Stages)->frame.y1,
              pane(v, DockWindow::Options)->frame.y2 + kDockGap);
    // Заголовок, «—» и содержимое — внутри рамки.
    const DockPane& code = *pane(v, DockWindow::Code);
    EXPECT_EQ(code.content.y1, code.frame.y1 + kDockTitle);
    EXPECT_EQ(code.collapse.x2, code.frame.x2);
    EXPECT_EQ(width(code.collapse), kDockTitle);
    EXPECT_EQ(dock_column(DockWindow::Ai), 2);
    EXPECT_EQ(dock_title(DockWindow::Preview), "Предпросмотр");
}

TEST(Dock, MinimumsHoldWhileThereIsRoom) {
    DockLayout l = default_dock_layout();
    l.columns = {1, kDockMaxWeight, 1};
    l.heights.at(static_cast<std::size_t>(DockWindow::Options)) = kDockMaxWeight;
    const DockView v = Dock(l).view(kArea, kMeasure);
    EXPECT_EQ(width(pane(v, DockWindow::Scenarios)->frame), kDockMinWidth);
    EXPECT_EQ(width(pane(v, DockWindow::Code)->frame), kDockMinWidth);
    EXPECT_EQ(pane(v, DockWindow::Code)->frame.x2, 800);
    EXPECT_EQ(height(pane(v, DockWindow::Stages)->frame), kDockMinHeight);
    EXPECT_EQ(pane(v, DockWindow::About)->frame.y2, 600);
    // Места нет — по долям, но всё равно во всю ширину.
    const DockView tight = Dock().view(Rect{0, 0, 200, 100}, kMeasure);
    EXPECT_EQ(pane(tight, DockWindow::Code)->frame.x2, 200);
    EXPECT_LT(width(pane(tight, DockWindow::Scenarios)->frame), kDockMinWidth);
}

TEST(Dock, CollapseToLabelAndBack) {
    Dock dock;
    const DockView before = dock.view(kArea, kMeasure);
    const DockHit h =
        dock.press(center(pane(before, DockWindow::Presets)->collapse), kArea, kMeasure);
    EXPECT_EQ(h.kind, DockHit::Kind::Collapse);
    EXPECT_TRUE(dock.collapsed(DockWindow::Presets));
    const DockView v = dock.view(kArea, kMeasure);
    EXPECT_EQ(pane(v, DockWindow::Presets), nullptr);
    ASSERT_EQ(v.labels.size(), 1U);
    EXPECT_EQ(v.labels[0].window, DockWindow::Presets);
    EXPECT_EQ(v.labels[0].rect.y2, 600) << "ярлыки — полосой внизу";
    EXPECT_EQ(width(v.labels[0].rect), kMeasure(dock_title(DockWindow::Presets)) + 12);
    // Оставшееся окно столбца — до полосы ярлыков.
    EXPECT_EQ(pane(v, DockWindow::Scenarios)->frame.y2, 600 - kDockLabelStrip - kDockGap);
    EXPECT_EQ(dock.press(center(v.labels[0].rect), kArea, kMeasure).kind, DockHit::Kind::Label);
    EXPECT_FALSE(dock.collapsed(DockWindow::Presets));
    EXPECT_EQ(dock.view(kArea, kMeasure).panes, before.panes) << "на прежнем месте";

    // Весь столбец свёрнут — его нет, прочие — во всю ширину.
    dock.collapse(DockWindow::Scenarios);
    dock.collapse(DockWindow::Presets);
    const DockView two = dock.view(kArea, kMeasure);
    EXPECT_EQ(pane(two, DockWindow::Options)->frame.x1, 0);
    EXPECT_EQ(two.labels.size(), 2U);
    EXPECT_EQ(two.splitters.size(), 1U + 2U + 2U);
    dock.reset();
    EXPECT_EQ(dock.layout(), default_dock_layout());
}

TEST(Dock, SplittersDragWithMinimums) {
    Dock dock;
    const DockView v = dock.view(kArea, kMeasure);
    const auto column_splitter = std::ranges::find_if(v.splitters, [](const DockSplitter& s) {
        return s.kind == DockSplitter::Kind::Column && s.index == 0;
    });
    ASSERT_NE(column_splitter, v.splitters.end());
    const int left = width(pane(v, DockWindow::Scenarios)->frame);
    const int right = width(pane(v, DockWindow::Code)->frame);
    const Vec2 at = center(column_splitter->rect);
    EXPECT_EQ(dock.press(at, kArea, kMeasure).kind, DockHit::Kind::Splitter);
    EXPECT_TRUE(dock.dragging());
    dock.drag({.x = at.x + 50, .y = at.y});
    const DockView moved = dock.view(kArea, kMeasure);
    EXPECT_NEAR(width(pane(moved, DockWindow::Scenarios)->frame), left + 50, 1);
    EXPECT_NEAR(width(pane(moved, DockWindow::Code)->frame), right, 1) << "третий — на месте";
    dock.drag({.x = -500, .y = at.y});
    EXPECT_EQ(width(pane(dock.view(kArea, kMeasure), DockWindow::Scenarios)->frame), kDockMinWidth);
    dock.release();
    EXPECT_FALSE(dock.dragging());
    dock.drag({.x = 700, .y = at.y});
    EXPECT_EQ(width(pane(dock.view(kArea, kMeasure), DockWindow::Scenarios)->frame), kDockMinWidth)
        << "отпущен — не тянется";

    // Между окнами столбца: «Опции» выше, «О сценарии» — как был.
    const DockView rows = dock.view(kArea, kMeasure);
    const auto row = std::ranges::find_if(rows.splitters, [](const DockSplitter& s) {
        return s.kind == DockSplitter::Kind::Row &&
               s.index == static_cast<int>(DockWindow::Options);
    });
    ASSERT_NE(row, rows.splitters.end());
    const int options = height(pane(rows, DockWindow::Options)->frame);
    const int about = height(pane(rows, DockWindow::About)->frame);
    const Vec2 r = center(row->rect);
    (void)dock.press(r, kArea, kMeasure);
    dock.drag({.x = r.x, .y = r.y + 30});
    dock.release();
    const DockView after = dock.view(kArea, kMeasure);
    EXPECT_NEAR(height(pane(after, DockWindow::Options)->frame), options + 30, 1);
    EXPECT_NEAR(height(pane(after, DockWindow::About)->frame), about, 1);
}

TEST(Dock, HitFindsWhatIsUnderThePoint) {
    Dock dock;
    dock.collapse(DockWindow::Ai);
    const DockView v = dock.view(kArea, kMeasure);
    EXPECT_EQ(dock.hit(center(pane(v, DockWindow::Code)->content), kArea, kMeasure).kind,
              DockHit::Kind::Pane);
    const DockHit h = dock.hit(center(pane(v, DockWindow::Code)->collapse), kArea, kMeasure);
    EXPECT_EQ(h.kind, DockHit::Kind::Collapse);
    EXPECT_EQ(h.window, DockWindow::Code);
    EXPECT_EQ(dock.hit(center(v.labels.at(0).rect), kArea, kMeasure).window, DockWindow::Ai);
    EXPECT_EQ(dock.hit({.x = 900, .y = 10}, kArea, kMeasure).kind, DockHit::Kind::None);
    // Нажатие по окну раскладку не меняет.
    const DockLayout l = dock.layout();
    EXPECT_EQ(dock.press(center(pane(v, DockWindow::Code)->content), kArea, kMeasure).kind,
              DockHit::Kind::Pane);
    EXPECT_EQ(dock.layout(), l);
}

TEST(Dock, LayoutRoundTripsThroughAppState) {
    DockLayout l = default_dock_layout();
    l.columns = {300, 300, 400};
    l.heights.at(static_cast<std::size_t>(DockWindow::Code)) = 900;
    l.collapsed.at(static_cast<std::size_t>(DockWindow::Presets)) = true;
    l.collapsed.at(static_cast<std::size_t>(DockWindow::Ai)) = true;
    const std::vector<std::pair<std::string, std::string>> lines = dock_lines(l);
    ASSERT_EQ(lines.size(), 3U);
    EXPECT_EQ(lines[0], (std::pair<std::string, std::string>{"DockColumns", "300,300,400"}));
    EXPECT_EQ(lines[2], (std::pair<std::string, std::string>{"DockCollapsed", "presets,ai"}));

    AppState state;
    state.dock = l;
    const std::string text = write_app_state(state, "\n");
    EXPECT_NE(text.find("DockHeights=600,400,450,330,220,900,250,200\n"), std::string::npos)
        << text;
    EXPECT_EQ(read_app_state(text), state);
    // Не меняли — в файле её нет.
    EXPECT_EQ(write_app_state(AppState{}, "\n").find("Dock"), std::string::npos);
    EXPECT_FALSE(read_app_state("[App]\nLastProfile=1\n").dock.has_value());
}

TEST(Dock, BrokenLayoutIsDefault) {
    const std::string heights = "600,400,450,330,220,550,250,200";
    EXPECT_TRUE(parse_dock("240,380,380", heights, "").has_value());
    for (const std::string_view columns :
         {"240,380", "240,380,380,1", "0,380,380", "240,x,380", "240,380,99999", ""})
        EXPECT_FALSE(parse_dock(columns, heights, "").has_value()) << columns;
    EXPECT_FALSE(parse_dock("240,380,380", "1,2,3", "").has_value());
    // Незнакомое свёрнутое — мимо.
    const std::optional<DockLayout> read = parse_dock("240,380,380", heights, "code, laser ,");
    ASSERT_TRUE(read.has_value());
    const DockLayout l = read.value_or(DockLayout{});
    EXPECT_TRUE(l.collapsed.at(static_cast<std::size_t>(DockWindow::Code)));
    EXPECT_EQ(std::ranges::count(l.collapsed, true), 1);
    EXPECT_EQ(parse_dock_key("stages"), DockWindow::Stages);
    EXPECT_FALSE(parse_dock_key("laser").has_value());
}

}  // namespace
}  // namespace aim::core
