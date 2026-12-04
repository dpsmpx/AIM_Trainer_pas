// Экран «Конструктора» без окна (D-110): вкладки и кнопки сверху, окна по
// раскладке ниже, фокус — окну под щелчком, Ctrl+Z / Ctrl+Y — по вкладке,
// раскладка изменилась — SaveDock.

#include "core/studio_screen.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/catalog.h"

namespace aim::core {
namespace {

constexpr Field kField{.w = 1000, .h = 700};

Vec2 center(const Rect& r) {
    return {.x = (r.x1 + r.x2) / 2.0, .y = (r.y1 + r.y2) / 2.0};
}

ClickInput left(Vec2 p) {
    return {.button = MouseButton::Left, .position = p, .time = 0, .raw = false};
}

KeyInput ctrl(char letter, bool shift = false) {
    return {.key = Key::Shortcut, .time = 0, .letter = letter, .shift = shift};
}

Scenario own(std::string name) {
    Scenario s;
    s.name = std::move(name);
    return s;
}

template <typename T>
int count(const std::vector<StudioScreenRequest>& requests) {
    return static_cast<int>(std::ranges::count_if(
        requests, [](const StudioScreenRequest& r) { return std::holds_alternative<T>(r); }));
}

class StudioScreenTest : public ::testing::Test {
protected:
    StudioScreenTest() {
        profile_.scenarios = {own("Флики"), own("Трекинг")};
        number_scenarios(profile_.scenarios);
        screen_.set_field(kField);
        screen_.enter();
    }

    [[nodiscard]] Rect button(StudioButton b) const {
        const StudioView v = screen_.view();
        const auto it = std::ranges::find(v.buttons, b, &StudioButtonView::button);
        return it->rect;
    }
    [[nodiscard]] const DockPane& pane(DockWindow w) const {
        view_ = screen_.view();
        return *std::ranges::find(view_.dock.panes, w, &DockPane::window);
    }
    void size_to(int size) {
        StudioState s = screen_.studio().state();
        s.stages.front().variants.front().target_size = size;
        screen_.studio().apply(s, "size");
    }

    Profile profile_;
    StudioScreen screen_{profile_};
    mutable StudioView view_;
};

TEST_F(StudioScreenTest, BarHoldsTabsAndButtonsAboveTheWindows) {
    screen_.studio().open(1);
    screen_.studio().open(2);
    const StudioView v = screen_.view();
    ASSERT_EQ(v.tabs.size(), 2U);
    ASSERT_EQ(v.buttons.size(), static_cast<std::size_t>(kStudioButtons));
    // Кнопки — у правого края по порядку, вкладки — левее них.
    EXPECT_EQ(v.buttons.front().button, StudioButton::Start);
    EXPECT_EQ(v.buttons.back().button, StudioButton::Menu);
    EXPECT_LE(v.buttons.back().rect.x2, kField.w);
    for (std::size_t i = 1; i < v.buttons.size(); ++i)
        EXPECT_LT(v.buttons[i - 1].rect.x2, v.buttons[i].rect.x1);
    EXPECT_LT(v.tabs.back().rect.x2, v.buttons.front().rect.x1);
    EXPECT_LT(v.tabs.front().rect.x2, v.tabs.back().rect.x1);
    for (const StudioTabView& t : v.tabs) {
        EXPECT_GE(t.rect.x2 - t.rect.x1, kStudioTabMin);
        EXPECT_LE(t.rect.x2 - t.rect.x1, kStudioTabMax);
        EXPECT_GE(t.close.x1, t.rect.x1);
        EXPECT_LE(t.close.x2, t.rect.x2);
    }
    // Окна — под полосой, во всё окно.
    EXPECT_GT(v.dock_area.y1, kStudioBar);
    EXPECT_EQ(v.dock_area.y2, kField.h);
    EXPECT_EQ(v.dock_area.x2, kField.w);
    EXPECT_EQ(v.dock.panes.size(), static_cast<std::size_t>(kDockWindows));
    EXPECT_EQ(screen_.tab_title(0), "Флики");
}

TEST_F(StudioScreenTest, ManyTabsShrinkToFit) {
    for (int i = 0; i < 30; ++i)
        profile_.scenarios.push_back(own("Длинное имя сценария " + std::to_string(i)));
    number_scenarios(profile_.scenarios);
    for (const Scenario& s : profile_.scenarios)
        screen_.studio().open(s.id);
    StudioView v = screen_.view();
    ASSERT_FALSE(v.tabs.empty());
    EXPECT_LT(v.tabs.size(), profile_.scenarios.size()) << "все не помещаются";
    EXPECT_LT(v.tabs.back().rect.x2, v.buttons.front().rect.x1);
    EXPECT_GE(v.tabs.front().rect.x2 - v.tabs.front().rect.x1, kStudioTabNarrow);
    // Выбранная — на виду: последняя открытая и первая.
    EXPECT_EQ(v.tabs.back().tab, screen_.studio().current());
    screen_.studio().select(0);
    v = screen_.view();
    EXPECT_EQ(v.tabs.front().tab, 0);
    // Вкладок поменьше — все, уже поровну.
    while (screen_.studio().tab_count() > 8)
        screen_.studio().close(screen_.studio().tab_count() - 1);
    v = screen_.view();
    EXPECT_EQ(v.tabs.size(), 8U);
    EXPECT_LT(v.tabs.back().rect.x2, v.buttons.front().rect.x1);
}

TEST_F(StudioScreenTest, TabClickSelectsAndCrossCloses) {
    screen_.studio().open(1);
    screen_.studio().open(2);
    StudioView v = screen_.view();
    EXPECT_EQ(screen_.click(left(center(v.tabs[0].rect))), StudioAction::None);
    EXPECT_EQ(screen_.studio().current(), 0);
    EXPECT_EQ(screen_.click(left(center(v.tabs[1].close))), StudioAction::None);
    EXPECT_EQ(screen_.studio().tab_count(), 1);
    EXPECT_NE(find_scenario(profile_, 2), nullptr) << "закрыта вкладка, не сценарий";
    v = screen_.view();
    screen_.click(left(center(v.tabs[0].close)));
    EXPECT_EQ(screen_.studio().tab_count(), 0);
    EXPECT_TRUE(screen_.view().tabs.empty());
}

TEST_F(StudioScreenTest, StartSettlesTheTab) {
    EXPECT_EQ(screen_.click(left(center(button(StudioButton::Start)))), StudioAction::None)
        << "без вкладки — нечего начинать";
    screen_.studio().open(1);
    size_to(50);
    (void)screen_.take_requests();
    EXPECT_EQ(screen_.click(left(center(button(StudioButton::Start)))), StudioAction::Start);
    // Прежний набор больше не играется — его реплей рекорда переходит (D-95).
    EXPECT_EQ(count<ScenarioChanged>(screen_.take_requests()), 1);
}

TEST_F(StudioScreenTest, EscapeAndMenuButtonClose) {
    screen_.studio().open(1);
    size_to(50);
    (void)screen_.take_requests();
    EXPECT_EQ(screen_.key({.key = Key::Escape}), StudioAction::Close);
    EXPECT_EQ(count<ScenarioChanged>(screen_.take_requests()), 1);
    EXPECT_EQ(screen_.click(left(center(button(StudioButton::Menu)))), StudioAction::Close);
    // Прочие клавиши — ничего.
    EXPECT_EQ(screen_.key({.key = Key::Enter}), StudioAction::None);
    EXPECT_EQ(screen_.key({.key = Key::R}), StudioAction::None);
}

TEST_F(StudioScreenTest, CtrlZAndCtrlYUndoAndRedoTheTab) {
    screen_.studio().open(1);
    size_to(50);
    screen_.key(ctrl('z'));
    EXPECT_EQ(find_scenario(profile_, 1)->stages.front().variants.front().target_size, 40);
    screen_.key(ctrl('y'));
    EXPECT_EQ(find_scenario(profile_, 1)->stages.front().variants.front().target_size, 50);
    screen_.key(ctrl('z'));
    screen_.key(ctrl('z', true));
    EXPECT_EQ(find_scenario(profile_, 1)->stages.front().variants.front().target_size, 50)
        << "Ctrl+Shift+Z — повтор";
    // Прочие буквы — не отмена.
    screen_.key(ctrl('c'));
    EXPECT_EQ(find_scenario(profile_, 1)->stages.front().variants.front().target_size, 50);
}

TEST_F(StudioScreenTest, FocusFollowsTheClickedWindow) {
    screen_.studio().open(1);
    EXPECT_EQ(screen_.focus(), std::nullopt);
    screen_.click(left(center(pane(DockWindow::Options).content)));
    EXPECT_EQ(screen_.focus(), DockWindow::Options);
    // Правка в другом окне — отдельной правкой, даже с тем же ключом.
    size_to(50);
    screen_.click(left(center(pane(DockWindow::Code).content)));
    EXPECT_EQ(screen_.focus(), DockWindow::Code);
    size_to(60);
    screen_.key(ctrl('z'));
    EXPECT_EQ(find_scenario(profile_, 1)->stages.front().variants.front().target_size, 50);
    // Свёрнутое окно — без фокуса.
    screen_.click(left(center(pane(DockWindow::Code).collapse)));
    EXPECT_EQ(screen_.focus(), std::nullopt);
    screen_.enter();
    EXPECT_EQ(screen_.focus(), std::nullopt);
}

TEST_F(StudioScreenTest, CollapseExpandAndDefaultSaveTheLayout) {
    (void)screen_.take_requests();
    screen_.click(left(center(pane(DockWindow::Ai).collapse)));
    EXPECT_TRUE(screen_.dock().collapsed(DockWindow::Ai));
    std::vector<StudioScreenRequest> r = screen_.take_requests();
    ASSERT_EQ(count<SaveDock>(r), 1);
    EXPECT_EQ(std::get<SaveDock>(r.front()).layout, screen_.dock().layout());
    // Ярлык — окно на месте и с фокусом.
    const StudioView v = screen_.view();
    ASSERT_EQ(v.dock.labels.size(), 1U);
    screen_.click(left(center(v.dock.labels.front().rect)));
    EXPECT_FALSE(screen_.dock().collapsed(DockWindow::Ai));
    EXPECT_EQ(screen_.focus(), DockWindow::Ai);
    EXPECT_EQ(count<SaveDock>(screen_.take_requests()), 1);
    // По умолчанию и так — записывать нечего.
    screen_.click(left(center(button(StudioButton::DefaultLayout))));
    EXPECT_TRUE(screen_.take_requests().empty());
    screen_.click(left(center(pane(DockWindow::Ai).collapse)));
    (void)screen_.take_requests();
    screen_.click(left(center(button(StudioButton::DefaultLayout))));
    EXPECT_EQ(screen_.dock().layout(), default_dock_layout());
    EXPECT_EQ(count<SaveDock>(screen_.take_requests()), 1);
    // Раскладка из файла — на месте.
    DockLayout saved = default_dock_layout();
    saved.collapsed.at(static_cast<std::size_t>(DockWindow::Preview)) = true;
    screen_.set_layout(saved);
    EXPECT_TRUE(screen_.dock().collapsed(DockWindow::Preview));
}

TEST_F(StudioScreenTest, SplitterIsSavedWhenReleased) {
    const StudioView v = screen_.view();
    const auto it =
        std::ranges::find(v.dock.splitters, DockSplitter::Kind::Column, &DockSplitter::kind);
    ASSERT_NE(it, v.dock.splitters.end());
    const Vec2 at = center(it->rect);
    (void)screen_.take_requests();
    screen_.click(left(at));
    ASSERT_TRUE(screen_.dragging());
    screen_.drag({.x = at.x + 60, .y = at.y}, true);
    EXPECT_TRUE(screen_.take_requests().empty()) << "пока тянут — не пишется";
    screen_.drag({.x = at.x + 60, .y = at.y}, false);
    EXPECT_FALSE(screen_.dragging());
    const std::vector<StudioScreenRequest> r = screen_.take_requests();
    ASSERT_EQ(count<SaveDock>(r), 1);
    EXPECT_NE(std::get<SaveDock>(r.front()).layout, default_dock_layout());
}

TEST_F(StudioScreenTest, PreviewShowsTheVariantOrTheChosenPreset) {
    EXPECT_FALSE(screen_.preview_options()) << "вкладок нет";
    screen_.studio().open(1);
    size_to(50);
    ASSERT_TRUE(screen_.preview_options());
    EXPECT_EQ(screen_.preview_options().value_or(MeasureOptions{}).target_size, 50);
    // Фокус на «Предустановленных» — выбранная запись каталога.
    screen_.click(left(center(pane(DockWindow::Presets).content)));
    ASSERT_EQ(screen_.focus(), DockWindow::Presets);
    ASSERT_TRUE(screen_.preview_options());
    EXPECT_EQ(screen_.preview_options().value_or(MeasureOptions{}),
              normalized(first_stage_preview(catalog_scenario(screen_.lists().entry()))));
}

TEST_F(StudioScreenTest, AiNeedsRoom) {
    EXPECT_FALSE(screen_.ai_area());
    for (int i = 0; i < kDockWindows; ++i) {
        const auto w = static_cast<DockWindow>(i);
        if (w != DockWindow::Ai) screen_.click(left(center(pane(w).collapse)));
    }
    const std::optional<Rect> area = screen_.ai_area();
    ASSERT_TRUE(area);
    const Rect bounds = area.value_or(Rect{});
    EXPECT_GE(bounds.x2 - bounds.x1, kAiMinW);
    EXPECT_GE(bounds.y2 - bounds.y1, kAiMinH);
    screen_.focus_window(DockWindow::Ai);
    EXPECT_EQ(screen_.focus(), DockWindow::Ai);
}

TEST_F(StudioScreenTest, OnlyTheLeftButtonActs) {
    screen_.studio().open(1);
    const ClickInput right{.button = MouseButton::Right,
                           .position = center(button(StudioButton::Start)),
                           .time = 0,
                           .raw = false};
    EXPECT_EQ(screen_.click(right), StudioAction::None);
}

}  // namespace
}  // namespace aim::core
