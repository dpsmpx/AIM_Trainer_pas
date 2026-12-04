// Окна «Сценарии» и «Предустановленные» «Конструктора» (D-110) без окна:
// кнопки потоком, список с выбором щелчком и открытием вторым щелчком
// (D-70), закрепить, удалить со вторым щелчком, копия предустановленного
// вкладкой (D-109), описание выбранной записи каталога (D-105).

#include "core/studio_lists.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/catalog.h"
#include "core/studio_screen.h"

namespace aim::core {
namespace {

const Measure kMeasure = [](std::string_view s) { return utf8_length(s) * 7; };
constexpr Rect kContent{0, 0, 400, 500};

Vec2 center(const Rect& r) {
    return {.x = (r.x1 + r.x2) / 2.0, .y = (r.y1 + r.y2) / 2.0};
}

template <typename T>
int count(const std::vector<StudioRequest>& requests) {
    return static_cast<int>(std::ranges::count_if(
        requests, [](const StudioRequest& r) { return std::holds_alternative<T>(r); }));
}

class StudioListsTest : public ::testing::Test {
protected:
    StudioListsTest() {
        for (const char* name : {"Флики", "Трекинг", "Реакция"}) {
            Scenario s;
            s.name = name;
            profile_.scenarios.push_back(s);
        }
        number_scenarios(profile_.scenarios);
        lists_.sync(studio_);
    }

    ListAction click(DockWindow w, Vec2 p) {
        return lists_.click(w, studio_, p, kContent, kMeasure);
    }
    [[nodiscard]] Rect button(DockWindow w, ListButton b) const {
        const ListView v = w == DockWindow::Scenarios
                               ? lists_.scenarios_view(kContent, studio_, kMeasure)
                               : lists_.presets_view(kContent, studio_, kMeasure);
        for (const auto& [button, rect] : v.buttons)
            if (button == b) return rect;
        ADD_FAILURE() << "нет кнопки";
        return {};
    }
    [[nodiscard]] Rect row(DockWindow w, int item) const {
        const ListView v = w == DockWindow::Scenarios
                               ? lists_.scenarios_view(kContent, studio_, kMeasure)
                               : lists_.presets_view(kContent, studio_, kMeasure);
        for (const ListRow& r : v.rows)
            if (r.item == item) return r.rect;
        ADD_FAILURE() << "нет строки";
        return {};
    }

    Profile profile_;
    Studio studio_{profile_};
    StudioLists lists_;
};

TEST_F(StudioListsTest, ButtonsFlowAndRowsFollow) {
    const ListView v = lists_.scenarios_view(kContent, studio_, kMeasure);
    ASSERT_EQ(v.buttons.size(), 6U);
    EXPECT_EQ(v.total, 3);
    ASSERT_EQ(v.rows.size(), 3U);
    for (const auto& [b, r] : v.buttons) {
        EXPECT_LE(r.x2, kContent.x2);
        EXPECT_LT(r.y2, v.rows.front().rect.y1);
    }
    // Узкое окно — кнопки в несколько строк, список ниже.
    const ListView narrow = lists_.scenarios_view({0, 0, 160, 500}, studio_, kMeasure);
    EXPECT_GT(narrow.buttons.back().second.y1, narrow.buttons.front().second.y1);
    EXPECT_GT(narrow.rows.front().rect.y1, narrow.buttons.back().second.y2);
    EXPECT_EQ(lists_.selected(), 1) << "вкладок нет — первый свой";
}

TEST_F(StudioListsTest, ClickSelectsAndClickOnSelectedOpens) {
    click(DockWindow::Scenarios, center(row(DockWindow::Scenarios, 1)));
    EXPECT_EQ(lists_.selected(), 2);
    EXPECT_EQ(studio_.tab_count(), 0);
    click(DockWindow::Scenarios, center(row(DockWindow::Scenarios, 1)));
    ASSERT_EQ(studio_.tab_count(), 1);
    EXPECT_EQ(studio_.scenario()->id, 2);
    // «Открыть» — выбранный.
    click(DockWindow::Scenarios, center(row(DockWindow::Scenarios, 2)));
    click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Open)));
    EXPECT_EQ(studio_.tab_count(), 2);
    EXPECT_EQ(studio_.scenario()->id, 3);
}

TEST_F(StudioListsTest, PinTogglesAndSaves) {
    (void)studio_.take_requests();
    click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Pin)));
    EXPECT_TRUE(is_pinned(profile_, 1));
    EXPECT_EQ(count<SaveProfile>(studio_.take_requests()), 1);
    EXPECT_EQ(list_button_label(ListButton::Pin, true, false), "Открепить");
    click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Pin)));
    EXPECT_FALSE(is_pinned(profile_, 1));
}

TEST_F(StudioListsTest, DeleteWantsASecondClick) {
    studio_.open(1);
    lists_.sync(studio_);
    const Rect del = button(DockWindow::Scenarios, ListButton::Delete);
    click(DockWindow::Scenarios, center(del));
    EXPECT_TRUE(lists_.delete_armed());
    EXPECT_NE(find_scenario(profile_, 1), nullptr);
    // Щелчок мимо — не ждёт.
    click(DockWindow::Scenarios, center(row(DockWindow::Scenarios, 2)));
    EXPECT_FALSE(lists_.delete_armed());
    EXPECT_NE(find_scenario(profile_, 1), nullptr);
    click(DockWindow::Scenarios, center(row(DockWindow::Scenarios, 0)));
    click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Delete)));
    (void)studio_.take_requests();
    click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Delete)));
    EXPECT_EQ(find_scenario(profile_, 1), nullptr);
    EXPECT_EQ(studio_.tab_count(), 0) << "его вкладка закрыта";
    EXPECT_EQ(count<ScenarioDeleted>(studio_.take_requests()), 1);
    EXPECT_NE(lists_.selected(), 1) << "выбран другой";
    EXPECT_GT(lists_.selected(), 0);
}

TEST_F(StudioListsTest, NewLoadAndExportGoToTheMenu) {
    EXPECT_EQ(click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::New))),
              ListAction::Wizard);
    EXPECT_EQ(click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Load))),
              ListAction::Import);
    EXPECT_EQ(
        click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Export))),
        ListAction::Export);
    // Своих нет — экспортировать нечего.
    profile_.scenarios.clear();
    lists_.sync(studio_);
    EXPECT_EQ(lists_.selected(), 0);
    EXPECT_EQ(
        click(DockWindow::Scenarios, center(button(DockWindow::Scenarios, ListButton::Export))),
        ListAction::None);
}

TEST_F(StudioListsTest, PresetsSelectCopyAndPin) {
    ListView v = lists_.presets_view(kContent, studio_, kMeasure);
    EXPECT_EQ(v.total, kCatalogSize);
    EXPECT_GT(v.description.y2, v.description.y1) << "высокое окно — описание внизу";
    EXPECT_LT(v.rows.back().rect.y2, v.description.y1);
    const ListView small = lists_.presets_view({0, 0, 400, 150}, studio_, kMeasure);
    EXPECT_EQ(small.description.y2, small.description.y1) << "низкое — без описания";
    click(DockWindow::Presets, center(row(DockWindow::Presets, 2)));
    EXPECT_EQ(lists_.entry(), 2);
    click(DockWindow::Presets, center(button(DockWindow::Presets, ListButton::Copy)));
    ASSERT_EQ(profile_.scenarios.size(), 4U);
    ASSERT_EQ(studio_.tab_count(), 1) << "копия — вкладкой";
    EXPECT_FALSE(studio_.scenario()->builtin);
    const bool pinned = is_pinned(profile_, preset_id(2));
    click(DockWindow::Presets, center(button(DockWindow::Presets, ListButton::PinPreset)));
    EXPECT_NE(is_pinned(profile_, preset_id(2)), pinned);
}

TEST_F(StudioListsTest, PresetsFilterLikeTheMenu) {
    // Фильтр над списком (D-102, D-105): по кругу — сложности, затем
    // метки; строки — подходящие записи; выбранная, скрытая фильтром, —
    // та же.
    ListView v = lists_.presets_view(kContent, studio_, kMeasure);
    ASSERT_GT(v.filter.y2, v.filter.y1);
    EXPECT_LT(v.filter.y2, v.rows.front().rect.y1);
    EXPECT_EQ(v.total, kCatalogSize);
    EXPECT_EQ(v.all, kCatalogSize);
    click(DockWindow::Presets, center(row(DockWindow::Presets, 1)));
    ASSERT_EQ(lists_.entry(), 1);
    click(DockWindow::Presets, center(v.filter));
    const ListFilter f = lists_.presets_filter(studio_);
    EXPECT_EQ(f.kind, ListFilter::Kind::Difficulty);
    v = lists_.presets_view(kContent, studio_, kMeasure);
    EXPECT_LT(v.total, kCatalogSize);
    EXPECT_EQ(v.all, kCatalogSize);
    for (const ListRow& r : v.rows)
        EXPECT_TRUE(fits_filter(profile_.presets.at(static_cast<std::size_t>(r.item)), f));
    EXPECT_EQ(lists_.entry(), 1) << "выбранная — та же";
    // По кругу — снова «Все»; экран заново — «Все».
    for (int i = 0; i < 40 && lists_.presets_filter(studio_) != ListFilter{}; ++i)
        click(DockWindow::Presets, center(v.filter));
    EXPECT_EQ(lists_.presets_filter(studio_), ListFilter{});
    click(DockWindow::Presets, center(v.filter));
    lists_.reset();
    EXPECT_EQ(lists_.presets_filter(studio_), ListFilter{});
}

TEST_F(StudioListsTest, SelectionFollowsTheTabWhenItIsGone) {
    studio_.open(3);
    click(DockWindow::Scenarios, center(row(DockWindow::Scenarios, 1)));
    ASSERT_EQ(lists_.selected(), 2);
    delete_own(profile_, 2);
    lists_.sync(studio_);
    EXPECT_EQ(lists_.selected(), 3) << "сценарий вкладки";
}

TEST_F(StudioListsTest, WheelScrolls) {
    for (int i = 0; i < 20; ++i) {
        Scenario s;
        s.name = "Ещё " + std::to_string(i);
        profile_.scenarios.push_back(s);
    }
    number_scenarios(profile_.scenarios);
    constexpr Rect kSmall{0, 0, 400, 200};
    lists_.wheel(DockWindow::Scenarios, studio_, -2, kSmall, kMeasure);
    EXPECT_EQ(lists_.scenarios_view(kSmall, studio_, kMeasure).scroll, 2);
    lists_.wheel(DockWindow::Presets, studio_, -1, kSmall, kMeasure);
    EXPECT_EQ(lists_.presets_view(kSmall, studio_, kMeasure).scroll, 1);
    lists_.reset();
    EXPECT_EQ(lists_.scenarios_view(kSmall, studio_, kMeasure).scroll, 0);
}

TEST(StudioScreenLists, ScenariosWorkWithoutTabs) {
    Profile profile;
    Scenario s;
    s.name = "Флики";
    profile.scenarios = {s};
    number_scenarios(profile.scenarios);
    StudioScreen screen(profile);
    screen.set_field({.w = 1000, .h = 700});
    screen.enter();
    const std::optional<Rect> content = screen.content_of(DockWindow::Scenarios);
    ASSERT_TRUE(content);
    const ListView v =
        screen.lists().scenarios_view(content.value_or(Rect{}), screen.studio(), screen.measure());
    ASSERT_FALSE(v.rows.empty());
    const ClickInput click{.button = MouseButton::Left,
                           .position = center(v.rows.front().rect),
                           .time = 0,
                           .raw = false};
    // Выбран и так — щелчок открывает вкладку.
    EXPECT_EQ(screen.click(click), StudioAction::None);
    ASSERT_EQ(screen.studio().tab_count(), 1);
    EXPECT_EQ(screen.focus(), DockWindow::Scenarios);
    const auto new_button =
        std::ranges::find(v.buttons, ListButton::New, &std::pair<ListButton, Rect>::first);
    EXPECT_EQ(screen.click({.button = MouseButton::Left,
                            .position = center(new_button->second),
                            .time = 0,
                            .raw = false}),
              StudioAction::Wizard);
    // «Удалить» ждёт второго щелчка; щелчок в другом окне — не ждёт.
    const auto del =
        std::ranges::find(v.buttons, ListButton::Delete, &std::pair<ListButton, Rect>::first);
    screen.click(
        {.button = MouseButton::Left, .position = center(del->second), .time = 0, .raw = false});
    ASSERT_TRUE(screen.lists().delete_armed());
    const std::optional<Rect> presets = screen.content_of(DockWindow::Presets);
    ASSERT_TRUE(presets);
    screen.click({.button = MouseButton::Left,
                  .position = center(presets.value_or(Rect{})),
                  .time = 0,
                  .raw = false});
    EXPECT_FALSE(screen.lists().delete_armed());
    EXPECT_EQ(profile.scenarios.size(), 1U);
}

}  // namespace
}  // namespace aim::core
