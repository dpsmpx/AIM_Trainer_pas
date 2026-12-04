// Окна «Опции», «Этапы», «О сценарии» «Конструктора» (D-110) без окна:
// строки с прокруткой, правка сценария вкладки через Studio (отмена по
// вкладке, подряд — одной правкой), общие этап и вариант, заготовки
// (D-92), поля «О сценарии» как набраны.

#include "core/studio_panes.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/studio_screen.h"

namespace aim::core {
namespace {

const Measure kMeasure = [](std::string_view s) { return utf8_length(s) * 7; };
constexpr Rect kContent{0, 0, 400, 500};

Vec2 center(const Rect& r) {
    return {.x = (r.x1 + r.x2) / 2.0, .y = (r.y1 + r.y2) / 2.0};
}

class StudioPanesTest : public ::testing::Test {
protected:
    StudioPanesTest() {
        Scenario s;
        s.name = "Флики";
        profile_.scenarios = {s};
        number_scenarios(profile_.scenarios);
        studio_.open(1);
        panes_.sync(studio_);
    }

    void click(DockWindow w, Vec2 p) { panes_.click(w, studio_, p, kContent, kMeasure); }
    [[nodiscard]] const Scenario& scenario() const { return *find_scenario(profile_, 1); }
    [[nodiscard]] const MeasureOptions& variant(int stage = 0, int v = 0) const {
        return scenario()
            .stages.at(static_cast<std::size_t>(stage))
            .variants.at(static_cast<std::size_t>(v));
    }
    [[nodiscard]] PaneRow option_row(OptionRow row) const {
        for (const auto& [r, pane] : panes_.options_view(kContent, studio_).rows)
            if (r == row) return pane;
        ADD_FAILURE() << "нет строки";
        return {};
    }
    [[nodiscard]] PaneRow stage_row(StageRow row) const {
        for (const auto& [r, pane] : panes_.stages_view(kContent, studio_, kMeasure).rows)
            if (r == row) return pane;
        ADD_FAILURE() << "нет строки";
        return {};
    }
    [[nodiscard]] Rect about_line(AboutLine line) const {
        for (const auto& [l, rect] : panes_.about_view(kContent).lines)
            if (l == line) return rect;
        ADD_FAILURE() << "нет поля";
        return {};
    }
    void type(const std::string& s) { panes_.text(studio_, {.text = s, .time = 0}); }
    bool key(Key k) { return panes_.key(studio_, {.key = k}); }

    Profile profile_;
    Studio studio_{profile_};
    StudioPanes panes_;
};

TEST_F(StudioPanesTest, OptionRowsStepAndToggle) {
    const OptionsView v = panes_.options_view(kContent, studio_);
    EXPECT_EQ(v.total, static_cast<int>(shown_rows(variant()).size()));
    EXPECT_EQ(static_cast<int>(v.rows.size()), v.total) << "окно высокое — все строки";
    EXPECT_LT(v.presets.y2, v.rows.front().second.box.y1);
    const int size = variant().target_size;
    click(DockWindow::Options, center(option_row(OptionRow::Size).plus));
    click(DockWindow::Options, center(option_row(OptionRow::Size).plus));
    EXPECT_GT(variant().target_size, size);
    // Шаги подряд — одной правкой.
    ASSERT_TRUE(studio_.undo());
    EXPECT_EQ(variant().target_size, size);
    const bool bombs = variant().bombs;
    click(DockWindow::Options, center(option_row(OptionRow::Bombs).box));
    EXPECT_NE(variant().bombs, bombs);
    // Значение между «−» и «+» — ничего.
    const PaneRow r = option_row(OptionRow::Size);
    click(DockWindow::Options, {.x = (r.minus.x2 + r.plus.x1) / 2.0, .y = center(r.box).y});
    EXPECT_EQ(variant().target_size, size);
}

TEST_F(StudioPanesTest, PresetsListMarksAndSums) {
    const OptionsView closed = panes_.options_view(kContent, studio_);
    click(DockWindow::Options, center(closed.presets));
    ASSERT_TRUE(panes_.presets_open());
    // Заготовка, равная варианту, отмечена сразу (D-92).
    const auto mark = preset_index(variant());
    ASSERT_TRUE(mark);
    ASSERT_EQ(panes_.preset_marks(), std::vector<int>{mark.value_or(-1)});
    const OptionsView v = panes_.options_view(kContent, studio_);
    ASSERT_FALSE(v.preset_items.empty());
    // Другая заготовка того же стимула, что подходит, — отмечена, опции —
    // сумма отмеченных.
    const auto other = std::ranges::find_if(v.preset_items, [&](const auto& item) {
        return item.first != panes_.preset_marks().front() &&
               preset_fits(panes_.preset_marks(), item.first);
    });
    ASSERT_NE(other, v.preset_items.end());
    click(DockWindow::Options, center(other->second));
    EXPECT_EQ(panes_.preset_marks().size(), 2U);
    const auto sum = preset_sum(panes_.preset_marks());
    ASSERT_TRUE(sum);
    EXPECT_EQ(variant(), sum.value_or(MeasureOptions{}));
    // Мимо списка — закрыт.
    click(DockWindow::Options, {.x = 1, .y = kContent.y2 - 1.0});
    EXPECT_FALSE(panes_.presets_open());
}

TEST(StudioScreenPanes, EscapeClosesOnlyThePresetsList) {
    Profile profile;
    profile.scenarios = {Scenario{}};
    number_scenarios(profile.scenarios);
    StudioScreen screen(profile);
    screen.set_field({.w = 1000, .h = 700});
    screen.studio().open(1);
    screen.enter();
    const std::optional<Rect> options = screen.content_of(DockWindow::Options);
    ASSERT_TRUE(options);
    const Rect presets =
        screen.panes().options_view(options.value_or(Rect{}), screen.studio()).presets;
    screen.click(
        {.button = MouseButton::Left, .position = center(presets), .time = 0, .raw = false});
    ASSERT_TRUE(screen.panes().presets_open());
    EXPECT_EQ(screen.key({.key = Key::Escape}), StudioAction::None);
    EXPECT_FALSE(screen.panes().presets_open());
    EXPECT_EQ(screen.key({.key = Key::Escape}), StudioAction::Close);
}

TEST_F(StudioPanesTest, StageAndVariantTabsSelectAndAdd) {
    StagesView v = panes_.stages_view(kContent, studio_, kMeasure);
    ASSERT_EQ(v.stage_tabs.size(), 2U) << "этап и «+»";
    ASSERT_EQ(v.variant_tabs.size(), 2U);
    EXPECT_LT(v.stage_label.x2, v.stage_tabs.front().x1 + 1);
    click(DockWindow::Stages, center(v.stage_tabs.back()));
    ASSERT_EQ(scenario().stages.size(), 2U);
    EXPECT_EQ(panes_.stage(), 1);
    v = panes_.stages_view(kContent, studio_, kMeasure);
    click(DockWindow::Stages, center(v.variant_tabs.back()));
    ASSERT_EQ(scenario().stages[1].variants.size(), 2U);
    EXPECT_EQ(panes_.variant(), 1);
    // «Опции» правят выбранный вариант.
    const int size = variant(1, 1).target_size;
    click(DockWindow::Options, center(option_row(OptionRow::Size).plus));
    EXPECT_GT(variant(1, 1).target_size, size);
    EXPECT_EQ(variant(1, 0).target_size, size);
    EXPECT_EQ(variant(0, 0).target_size, size);
    // Вкладка этапа — выбрать, вариант — первый.
    v = panes_.stages_view(kContent, studio_, kMeasure);
    click(DockWindow::Stages, center(v.stage_tabs.front()));
    EXPECT_EQ(panes_.stage(), 0);
    EXPECT_EQ(panes_.variant(), 0);
}

TEST_F(StudioPanesTest, StageRowsEditMoveAndDelete) {
    click(DockWindow::Stages, center(stage_row(StageRow::Accuracy).plus));
    EXPECT_GT(scenario().stages[0].pass_accuracy, 0);
    click(DockWindow::Stages, center(stage_row(StageRow::Adapt).box));
    EXPECT_TRUE(scenario().stages[0].adapt.active());
    // Второй этап — сдвинуть на место первого: выбор идёт за ним.
    StagesView v = panes_.stages_view(kContent, studio_, kMeasure);
    click(DockWindow::Stages, center(v.stage_tabs.back()));
    ASSERT_EQ(panes_.stage(), 1);
    click(DockWindow::Stages, center(stage_row(StageRow::Move).minus));
    EXPECT_EQ(panes_.stage(), 0);
    EXPECT_EQ(scenario().stages[0].pass_accuracy, 0) << "без условия — теперь первый";
    click(DockWindow::Stages, center(stage_row(StageRow::DeleteStage).box));
    ASSERT_EQ(scenario().stages.size(), 1U);
    EXPECT_GT(scenario().stages[0].pass_accuracy, 0);
    // Последний этап и вариант не удаляются.
    click(DockWindow::Stages, center(stage_row(StageRow::DeleteStage).box));
    click(DockWindow::Stages, center(stage_row(StageRow::DeleteVariant).box));
    EXPECT_EQ(scenario().stages.size(), 1U);
    EXPECT_EQ(scenario().stages[0].variants.size(), 1U);
}

TEST_F(StudioPanesTest, SelectionFollowsUndo) {
    const StagesView v = panes_.stages_view(kContent, studio_, kMeasure);
    click(DockWindow::Stages, center(v.stage_tabs.back()));
    ASSERT_EQ(panes_.stage(), 1);
    studio_.undo();
    panes_.sync(studio_);
    EXPECT_EQ(panes_.stage(), 0) << "этапа 2 больше нет";
}

TEST_F(StudioPanesTest, AboutFieldsKeepWhatIsTyped) {
    click(DockWindow::About, center(about_line(AboutLine::Name)));
    ASSERT_EQ(panes_.typing(), AboutLine::Name);
    type(" быстрые");
    EXPECT_EQ(panes_.field(AboutLine::Name), "Флики быстрые");
    EXPECT_EQ(scenario().name, "Флики быстрые");
    type(" ");
    EXPECT_EQ(panes_.field(AboutLine::Name), "Флики быстрые ") << "пробел — ещё набирается";
    EXPECT_EQ(scenario().name, "Флики быстрые");
    key(Key::Backspace);
    // Набор в поле подряд — одной правкой.
    ASSERT_TRUE(studio_.undo());
    EXPECT_EQ(scenario().name, "Флики");
    panes_.sync(studio_);
    EXPECT_EQ(panes_.field(AboutLine::Name), "Флики") << "после отмены — как в сценарии";
    // Enter — следующее поле: описание, метки, автор, затем набора нет.
    EXPECT_TRUE(key(Key::Enter));
    EXPECT_EQ(panes_.typing(), AboutLine::Description);
    type("Разминка");
    EXPECT_EQ(scenario().about.description, "Разминка");
    key(Key::Tab);
    ASSERT_EQ(panes_.typing(), AboutLine::Tags);
    type("флик, усложнение, ");
    EXPECT_EQ(panes_.field(AboutLine::Tags), "флик, усложнение, ");
    EXPECT_EQ(scenario().about.tags, (std::vector<std::string>{"флик", "усложнение"}));
    key(Key::Enter);
    type("dp");
    EXPECT_EQ(scenario().about.author, "dp");
    key(Key::Enter);
    EXPECT_FALSE(panes_.typing());
    // Esc — выйти из поля; прочие клавиши — не его.
    click(DockWindow::About, center(about_line(AboutLine::Tags)));
    EXPECT_FALSE(key(Key::Shortcut));
    EXPECT_TRUE(key(Key::Escape));
    EXPECT_FALSE(panes_.typing());
    panes_.sync(studio_);
    EXPECT_EQ(panes_.field(AboutLine::Tags), "флик, усложнение") << "вне набора — как в сценарии";
}

TEST_F(StudioPanesTest, DifficultyCyclesAndVersionStays) {
    const Difficulty d = scenario().about.difficulty;
    click(DockWindow::About, center(about_line(AboutLine::Difficulty)));
    EXPECT_EQ(scenario().about.difficulty, next_difficulty(d));
    const int version = scenario().about.version;
    click(DockWindow::About, center(about_line(AboutLine::Version)));
    EXPECT_EQ(scenario().about.version, version);
    // Мимо полей — набора нет.
    click(DockWindow::About, center(about_line(AboutLine::Author)));
    ASSERT_TRUE(panes_.typing());
    click(DockWindow::About, {.x = 1, .y = kContent.y2 - 1.0});
    EXPECT_FALSE(panes_.typing());
}

TEST_F(StudioPanesTest, SmallWindowsScroll) {
    constexpr Rect kSmall{0, 0, 300, 120};
    OptionsView v = panes_.options_view(kSmall, studio_);
    ASSERT_LT(static_cast<int>(v.rows.size()), v.total);
    for (const auto& [row, r] : v.rows)
        EXPECT_LE(r.box.y2, kSmall.y2);
    panes_.wheel(DockWindow::Options, studio_, -2, kSmall, kMeasure);
    v = panes_.options_view(kSmall, studio_);
    EXPECT_EQ(v.scroll, 2);
    panes_.wheel(DockWindow::Options, studio_, -100, kSmall, kMeasure);
    v = panes_.options_view(kSmall, studio_);
    EXPECT_EQ(v.scroll + static_cast<int>(v.rows.size()), v.total) << "до конца, не дальше";
    panes_.wheel(DockWindow::Stages, studio_, -3, kSmall, kMeasure);
    EXPECT_EQ(panes_.stages_view(kSmall, studio_, kMeasure).scroll, 3);
    panes_.wheel(DockWindow::About, studio_, -1, kSmall, kMeasure);
    EXPECT_EQ(panes_.about_view(kSmall).scroll, 1);
    EXPECT_EQ(panes_.about_view(kContent).scroll, 0) << "всё помещается — без прокрутки";
    panes_.reset();
    EXPECT_EQ(panes_.options_view(kSmall, studio_).scroll, 0);
}

// ---- В «Конструкторе» ----

TEST(StudioScreenPanes, AboutTypingTakesTextAndCtrlZUndoesTheTab) {
    Profile profile;
    Scenario s;
    s.name = "Флики";
    profile.scenarios = {s};
    number_scenarios(profile.scenarios);
    StudioScreen screen(profile);
    screen.set_field({.w = 1000, .h = 700});
    screen.studio().open(1);
    screen.enter();
    const std::optional<Rect> about = screen.content_of(DockWindow::About);
    ASSERT_TRUE(about);
    // Имя — первое поле окна.
    const Vec2 name{.x = about.value_or(Rect{}).x1 + 30.0, .y = about.value_or(Rect{}).y1 + 10.0};
    screen.click({.button = MouseButton::Left, .position = name, .time = 0, .raw = false});
    EXPECT_EQ(screen.focus(), DockWindow::About);
    ASSERT_TRUE(screen.wants_text());
    screen.text({.text = "!", .time = 0});
    EXPECT_EQ(find_scenario(profile, 1)->name, "Флики!");
    screen.key({.key = Key::Shortcut, .time = 0, .letter = 'z', .shift = false, .ctrl = true});
    EXPECT_EQ(find_scenario(profile, 1)->name, "Флики");
    screen.drag(name, false);  // кадр: окна сверяются со сценарием
    EXPECT_EQ(screen.panes().field(AboutLine::Name), "Флики");
    // Esc — сперва из поля, затем — экран.
    EXPECT_EQ(screen.key({.key = Key::Escape}), StudioAction::None);
    EXPECT_FALSE(screen.wants_text());
    EXPECT_EQ(screen.key({.key = Key::Escape}), StudioAction::Close);
}

TEST(StudioScreenPanes, ClickInOptionsEditsTheTab) {
    Profile profile;
    profile.scenarios = {Scenario{}};
    number_scenarios(profile.scenarios);
    StudioScreen screen(profile);
    screen.set_field({.w = 1000, .h = 700});
    screen.studio().open(1);
    screen.enter();
    const std::optional<Rect> options = screen.content_of(DockWindow::Options);
    ASSERT_TRUE(options);
    const OptionsView v = screen.panes().options_view(options.value_or(Rect{}), screen.studio());
    const auto size =
        std::ranges::find(v.rows, OptionRow::Size, &std::pair<OptionRow, PaneRow>::first);
    ASSERT_NE(size, v.rows.end());
    const int before = profile.scenarios[0].stages[0].variants[0].target_size;
    screen.click({.button = MouseButton::Left,
                  .position = center(size->second.plus),
                  .time = 0,
                  .raw = false});
    EXPECT_EQ(screen.focus(), DockWindow::Options);
    EXPECT_GT(profile.scenarios[0].stages[0].variants[0].target_size, before);
    EXPECT_FALSE(screen.wants_text());
}

}  // namespace
}  // namespace aim::core
