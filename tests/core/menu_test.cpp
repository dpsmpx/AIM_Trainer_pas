// Главное меню без окна (core/menu.h) — как UpdateMenuInput и StartScreen
// образца; геометрия одна для отрисовки и попаданий (AUD-24).

#include "core/menu.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

#include "core/catalog.h"
#include "core/help.h"
#include "core/layout.h"
#include "core/theme_editor.h"

namespace aim::core {
namespace {

// Главный набор плана замера (D-97): первый вариант первого этапа.
MeasureOptions main_of(const std::optional<RunPlan>& plan) {
    if (!plan || plan->empty() || plan->front().variants.empty()) return {};
    return plan->front().variants.front();
}

// Меню давно открыто: кнопки режимов уже на месте.
constexpr Nanoseconds kEntered = ms(1'000);
constexpr Nanoseconds kLater = ms(5'000);

Vec2 center(const Rect& r) {
    return {(r.x1 + r.x2) / 2.0, (r.y1 + r.y2) / 2.0};
}

ClickInput click_at(Vec2 p, Nanoseconds t = kLater, MouseButton b = MouseButton::Left) {
    return {.button = b, .position = p, .time = t};
}

// Профиль со списком, как у прежних встроенных (D-65): свои копии
// встроенных — те же имена и этапы, номера 1…kPresetCount — закреплены по
// порядку, выбрана «Классика»; предустановленные — в программе (D-109).
Profile listed_profile() {
    Profile p;
    p.scenarios = builtin_scenarios();
    for (Scenario& s : p.scenarios)
        s.builtin.reset();
    p.pinned.clear();
    for (const Scenario& s : p.scenarios)
        p.pinned.push_back(s.id);
    p.selected = 1;
    return p;
}

// Свой сценарий s — в конец своих и закреплённых.
void add_pinned(Profile& p, Scenario s) {
    s.id = 0;
    s.builtin.reset();
    p.scenarios.push_back(std::move(s));
    number_scenarios(p.scenarios);
    pin(p, p.scenarios.back().id);
}

class MenuTest : public ::testing::Test {
protected:
    MenuTest() { menu_.enter(kEntered); }

    template <class T>
    [[nodiscard]] int count(const std::vector<MenuRequest>& requests) const {
        int n = 0;
        for (const MenuRequest& r : requests)
            n += std::holds_alternative<T>(r) ? 1 : 0;
        return n;
    }

    Profile profile_ = listed_profile();
    Menu menu_{profile_, 1, false};
};

TEST(MenuTutorial, ClicksPageAndLastClosesAndSaves) {
    Profile profile;
    Menu menu(profile, 1, true);
    menu.enter(kEntered);
    for (int step = 1; step < kTutorialSteps; ++step) {
        // Щелчок по строке сценария под туториалом замер не запускает.
        EXPECT_EQ(menu.click(click_at(center(menu_row(0, kLater)))), std::nullopt);
        EXPECT_EQ(menu.tutorial_step(), step);
        EXPECT_TRUE(menu.tutorial_shown());
    }
    EXPECT_EQ(menu.click(click_at({5, 5})), std::nullopt);
    EXPECT_FALSE(menu.tutorial_shown());
    EXPECT_TRUE(profile.tutorial_seen);
    EXPECT_EQ(menu.take_requests().size(), 1U);
}

TEST(MenuTutorial, EscapeSkipsAndMarksSeen) {
    Profile profile;
    Menu menu(profile, 1, true);
    menu.key({.key = Key::Escape, .time = kLater});
    EXPECT_FALSE(menu.tutorial_shown());
    EXPECT_FALSE(menu.quit_asked()) << "Esc туториала — не выход";
    EXPECT_TRUE(profile.tutorial_seen);
    EXPECT_EQ(menu.take_requests().size(), 1U);
}

TEST_F(MenuTest, EscapeAsksToQuitEnterQuitsEscapeStays) {
    // D-62: Esc в меню — плашка «Выйти?»; Enter — выход, Esc — обратно.
    menu_.key({.key = Key::Escape, .time = kLater});
    ASSERT_TRUE(menu_.quit_asked());
    for (const Key k : {Key::Space, Key::M, Key::R, Key::Up})
        menu_.key({.key = k, .time = kLater});
    EXPECT_TRUE(menu_.quit_asked()) << "прочие клавиши — ничего";
    EXPECT_TRUE(menu_.take_requests().empty());
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_FALSE(menu_.quit_asked()) << "Esc, Esc — обратно в меню";
    EXPECT_EQ(count<Quit>(menu_.take_requests()), 0);
    menu_.key({.key = Key::Escape, .time = kLater});
    menu_.key({.key = Key::Enter, .time = kLater});
    EXPECT_FALSE(menu_.quit_asked());
    EXPECT_EQ(count<Quit>(menu_.take_requests()), 1) << "Esc, Enter — выход";
    // Enter без плашки — ничего.
    menu_.key({.key = Key::Enter, .time = kLater});
    EXPECT_TRUE(menu_.take_requests().empty());
}

TEST_F(MenuTest, QuitPlateClosesOnClickAndOnlyFromBareMenu) {
    // Щелчок при плашке только закрывает её: эффекты меню не переключаются,
    // набор не запускается.
    const bool effects = profile_.settings.menu_effects;
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.click(click_at(center(menu_row(0, kLater)))), std::nullopt);
    EXPECT_FALSE(menu_.quit_asked());
    EXPECT_EQ(profile_.settings.menu_effects, effects);
    // Любой кнопкой мыши — тоже (D-62: щелчок закрывает её, как Esc).
    for (const MouseButton b : {MouseButton::Right, MouseButton::Middle, MouseButton::X1}) {
        menu_.key({.key = Key::Escape, .time = kLater});
        ASSERT_TRUE(menu_.quit_asked());
        menu_.click(click_at({5, 5}, kLater, b));
        EXPECT_FALSE(menu_.quit_asked());
    }
    EXPECT_EQ(profile_.settings.menu_effects, effects);
    // С открытой панелью Esc закрывает панель, а не спрашивает о выходе.
    menu_.click(click_at(center(mini_button(MiniButton::Help))));
    ASSERT_EQ(menu_.panel(), Panel::Help);
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_FALSE(menu_.quit_asked());
    // Возврат в меню из замера — без плашки.
    menu_.key({.key = Key::Escape, .time = kLater});
    menu_.enter(kLater);
    EXPECT_FALSE(menu_.quit_asked());
}

TEST_F(MenuTest, FirstClickSelectsSecondStartsAndRemembers) {
    // D-70: щелчок по невыбранной строке — выбрать (и в профиль), по
    // выбранной — замер.
    const Rect row = menu_row(3, kLater - kEntered);
    EXPECT_EQ(menu_.click(click_at(center(row))), std::nullopt);
    EXPECT_EQ(menu_.selected(), 3);
    EXPECT_EQ(profile_.selected, 3);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1) << "выбранный сценарий — в профиль";
    const auto plan = menu_.click(click_at(center(row)));
    ASSERT_TRUE(plan.has_value());
    EXPECT_EQ(main_of(plan).action, Action::Hover) << "«Слежение»";
    EXPECT_TRUE(menu_.take_requests().empty()) << "тот же сценарий — писать нечего";
}

TEST_F(MenuTest, HoverHighlightsButDoesNotSelect) {
    menu_.hover(center(menu_row(4, kLater)), kLater);
    EXPECT_EQ(menu_.hovered(), 4);
    EXPECT_EQ(menu_.selected(), 1) << "наведение не меняет выбранный (D-70)";
    menu_.hover({5, 5}, kLater);
    EXPECT_EQ(menu_.hovered(), std::nullopt);
    EXPECT_TRUE(menu_.take_requests().empty());
}

TEST_F(MenuTest, FilterShowsMatchingScenariosAndNewRow) {
    // Фильтр над списком (D-102): щелчок — следующий по кругу; строки —
    // подходящие сценарии, «Новый сценарий» и «+ Из каталога» (D-105);
    // выбор и наведение — по сценарию строки; выбранный, скрытый
    // фильтром, — на плашке.
    const auto new_item = static_cast<int>(profile_.scenarios.size());
    const int catalog_item = new_item + 1;
    EXPECT_EQ(menu_.list_filter(), ListFilter{});
    EXPECT_EQ(static_cast<int>(menu_.list_items().size()), new_item + 2);
    menu_.click(click_at(center(kMenuFilter)));
    EXPECT_EQ(menu_.list_filter().difficulty, Difficulty::Easy);
    EXPECT_EQ(menu_.list_items(), (std::vector<int>{0, 1, 7, new_item, catalog_item}));
    EXPECT_TRUE(menu_.take_requests().empty()) << "фильтр — не запись профиля";
    menu_.click(click_at(center(kMenuFilter)));
    EXPECT_EQ(menu_.list_filter().difficulty, Difficulty::Medium);
    EXPECT_EQ(menu_.list_items(), (std::vector<int>{2, 3, 5, 9, 13, 14, new_item, catalog_item}));
    menu_.hover(center(menu_row(1, kLater)), kLater);
    EXPECT_EQ(menu_.hovered(), 3);
    EXPECT_EQ(menu_.selected(), 1) << "«Классика» выбрана, хоть и скрыта";
    menu_.click(click_at(center(menu_row(2, kLater))));
    EXPECT_EQ(menu_.selected(), 5);
    EXPECT_EQ(profile_.selected, 5);
    menu_.click(click_at(center(menu_row(6, kLater))));
    EXPECT_EQ(menu_.selected(), new_item) << "«Новый сценарий» — за сценариями";
    // Метка игрока — после сложностей; убрана — фильтр снова «Все».
    profile_.scenarios[4].about.tags = {"флик"};
    menu_.click(click_at(center(kMenuFilter)));
    menu_.click(click_at(center(kMenuFilter)));
    menu_.click(click_at(center(kMenuFilter)));
    EXPECT_EQ(menu_.list_filter().tag, "флик");
    EXPECT_EQ(menu_.list_items(), (std::vector<int>{4, new_item, catalog_item}));
    profile_.scenarios[4].about.tags.clear();
    EXPECT_EQ(menu_.list_filter(), ListFilter{});
    EXPECT_EQ(static_cast<int>(menu_.list_items().size()), new_item + 2);
}

TEST_F(MenuTest, PlateStartsSelectedFirstIsScreen) {
    menu_.click(click_at(center(menu_row(0, kLater - kEntered))));
    EXPECT_EQ(menu_.selected(), 0);
    const auto plan = menu_.click(click_at(center(kPlate)));
    ASSERT_TRUE(plan.has_value());
    EXPECT_EQ(main_of(plan).stimulus, Stimulus::Screen) << "первым — замер на цвет (D-37)";
}

TEST_F(MenuTest, ButtonIsHitWhereItIsDrawnDuringEntry) {
    // Сразу после входа кнопка 0 ниже своего места на 20 px (AUD-24: у
    // образца попадание проверялось по месту без сдвига).
    const Rect drawn = menu_row(0, 0);
    EXPECT_EQ(drawn.y1, kButtonsY + 20);
    const Rect resting = menu_row(0, kLater);
    EXPECT_EQ(resting.y1, kButtonsY);
    Menu menu(profile_, 1, false);
    menu.enter(kLater);
    EXPECT_EQ(menu.click(click_at({center(drawn).x, resting.y1 + 5.0}, kLater)), std::nullopt)
        << "место без сдвига — ещё не кнопка";
    EXPECT_EQ(menu.selected(), 1) << "и не выбор строки";
}

TEST_F(MenuTest, EmptySpaceTogglesEffectsRightClickDoesNothing) {
    const bool before = profile_.settings.menu_effects;
    EXPECT_EQ(menu_.click(click_at({400, 20}, kLater, MouseButton::Right)), std::nullopt);
    EXPECT_EQ(profile_.settings.menu_effects, before);
    EXPECT_TRUE(menu_.take_requests().empty());
    EXPECT_EQ(menu_.click(click_at({400, 20})), std::nullopt);
    EXPECT_NE(profile_.settings.menu_effects, before);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1) << "пишется сразу (D-47)";
}

TEST_F(MenuTest, InformationPanelsCloseOnAnyClick) {
    menu_.click(click_at(center(mini_button(MiniButton::Achievements))));
    EXPECT_EQ(menu_.panel(), Panel::Achievements);
    // Щелчок по кнопке набора под панелью только закрывает её.
    EXPECT_EQ(menu_.click(click_at(center(menu_row(0, kLater)))), std::nullopt);
    EXPECT_EQ(menu_.panel(), Panel::None);
}

// Строка «Новый сценарий» — за закреплёнными (D-65, D-109), за ней — «+ Из
// каталога» (D-105).
int new_row(const Profile& p) {
    return static_cast<int>(p.pinned.size());
}

// Строка index списка на виду (встроенных с волной D-103 больше, чем строк
// сразу): список — к началу, затем вниз до неё; видимый номер строки.
int to_row(Menu& menu, int index) {
    menu.key({.key = Key::PageUp, .time = kLater});
    menu.key({.key = Key::PageUp, .time = kLater});
    for (int i = kMenuRows; i <= index; ++i)
        menu.key({.key = Key::Down, .time = kLater});
    return index - menu.list_scroll();
}

TEST_F(MenuTest, PencilOpensTheScenarioTab) {
    EXPECT_FALSE(menu_.full_window());
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(menu_row_edit(2, kLater))));
    EXPECT_EQ(menu_.panel(), Panel::Studio) << "«✎» — вкладка «Конструктора» (D-110)";
    EXPECT_TRUE(menu_.full_window()) << "«Конструктор» — во всё окно (D-110)";
    EXPECT_EQ(menu_.selected(), 2) << "«✎» и выбирает (D-70)";
    ASSERT_NE(menu_.studio().studio().scenario(), nullptr);
    EXPECT_EQ(menu_.studio().studio().scenario()->id, profile_.scenarios[2].id);
    // Правка — сразу в профиле (D-110).
    menu_.take_requests();
    StudioState st = menu_.studio().studio().state();
    st.stages.front().variants.front().target_size = 42;
    ASSERT_TRUE(menu_.studio().studio().apply(st));
    EXPECT_EQ(main_options(profile_.scenarios[2]).target_size, 42);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1);
    // «Начать» — этапы вкладки и замер её сценария; после замера — снова
    // «Конструктор».
    const StudioView v = menu_.studio().view();
    const auto start = std::ranges::find(v.buttons, StudioButton::Start, &StudioButtonView::button);
    const std::optional<RunPlan> plan = menu_.click(click_at(center(start->rect)));
    ASSERT_TRUE(plan.has_value());
    EXPECT_EQ(main_of(plan).target_size, 42);
    EXPECT_EQ(menu_.run_scenario(), profile_.scenarios[2].id);
    EXPECT_EQ(menu_.panel(), Panel::Studio);
    // Раскладка — запросом программе.
    menu_.click(click_at(center(v.dock.panes.back().collapse)));
    EXPECT_EQ(count<SaveDock>(menu_.take_requests()), 1);
    // Esc — к меню, сценарий вкладки выбран.
    menu_.key({.key = Key::Escape});
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_FALSE(menu_.full_window());
    EXPECT_EQ(menu_.selected(), 2);
}

TEST_F(MenuTest, StudioScenariosWindowWizardImportAndExport) {
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(menu_row_edit(2, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    menu_.take_requests();
    // Кнопка окна «Сценарии» — по нынешнему виду.
    const auto at = [&](ListButton b) {
        const StudioScreen& st = menu_.studio();
        const ListView v = st.lists().scenarios_view(st.content_of(DockWindow::Scenarios).value(),
                                                     st.studio(), st.measure());
        const auto it = std::ranges::find(v.buttons, b, &std::pair<ListButton, Rect>::first);
        return click_at(center(it->second));
    };
    menu_.click(at(ListButton::Export));
    std::vector<MenuRequest> r = menu_.take_requests();
    ASSERT_EQ(count<ExportScenario>(r), 1);
    EXPECT_EQ(std::get<ExportScenario>(r.front()).scenario, profile_.scenarios[2].id);
    menu_.click(at(ListButton::Load));
    EXPECT_EQ(count<ImportScenario>(menu_.take_requests()), 1);
    // Загруженный в «Конструкторе» — сразу вкладкой.
    Scenario loaded;
    loaded.name = "Загруженный";
    ASSERT_TRUE(menu_.import_scenario(loaded));
    EXPECT_EQ(menu_.studio().studio().tab_count(), 2);
    EXPECT_EQ(menu_.studio().studio().scenario()->name, "Загруженный");
    // «Новый» — мастер (поверх меню, 800×600); Esc — снова «Конструктор».
    menu_.click(at(ListButton::New));
    EXPECT_EQ(menu_.panel(), Panel::Wizard);
    EXPECT_FALSE(menu_.full_window());
    menu_.key({.key = Key::Escape});
    EXPECT_EQ(menu_.panel(), Panel::Studio);
    // «В редактор» — новым своим во вкладке.
    menu_.click(at(ListButton::New));
    const std::size_t before = profile_.scenarios.size();
    menu_.click(click_at(center(wizard_button(WizardButton::Editor))));
    EXPECT_EQ(menu_.panel(), Panel::Studio);
    ASSERT_EQ(profile_.scenarios.size(), before + 1);
    EXPECT_EQ(menu_.studio().studio().scenario()->id, profile_.scenarios.back().id);
    // «Начать» на последнем шаге — вкладкой и сразу замер; после — снова
    // «Конструктор».
    menu_.click(at(ListButton::New));
    std::optional<RunPlan> plan;
    for (int i = 0; i <= kWizardSteps && !plan; ++i)
        plan = menu_.click(click_at(center(wizard_button(WizardButton::Next))));
    ASSERT_TRUE(plan.has_value());
    EXPECT_EQ(menu_.panel(), Panel::Studio);
    EXPECT_EQ(profile_.scenarios.size(), before + 2);
    EXPECT_EQ(menu_.run_scenario(), profile_.scenarios.back().id);
}

TEST_F(MenuTest, NewRowOpensWizardEmptyEditorIsANewTab) {
    const int add = new_row(profile_);
    // Плашка при выбранном «Новом сценарии» — тоже мастер (D-101), не
    // замер; на его первом шаге — «Пустой редактор»: новый сценарий во
    // вкладке «Конструктора» (D-110).
    menu_.click(click_at(center(menu_row(to_row(menu_, add), kLater))));
    EXPECT_EQ(menu_.selected(), add);
    EXPECT_EQ(profile_.selected, 1) << "«Новый сценарий» — не сценарий профиля";
    EXPECT_EQ(menu_.panel(), Panel::None) << "первый щелчок только выбирает";
    EXPECT_EQ(menu_.click(click_at(center(kPlate))), std::nullopt);
    ASSERT_EQ(menu_.panel(), Panel::Wizard);
    EXPECT_FALSE(menu_.wants_text());
    menu_.take_requests();
    menu_.click(click_at(center(wizard_button(WizardButton::Back))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    ASSERT_EQ(profile_.scenarios.size(), builtin_scenarios().size() + 1);
    EXPECT_EQ(profile_.scenarios.back().name, "Новый сценарий");
    EXPECT_EQ(main_options(profile_.scenarios.back()), MeasureOptions{});
    EXPECT_TRUE(is_pinned(profile_, profile_.scenarios.back().id)) << "свой — закреплён (D-109)";
    EXPECT_EQ(menu_.studio().studio().scenario()->id, profile_.scenarios.back().id);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1) << "сразу записан (D-110)";
}

// Мастер упражнения (D-101): «Новый сценарий» — мастер; ответы — плитками,
// шаги — «Дальше», Enter, вкладки, «Назад», Backspace; Esc — к меню без
// записи.
void open_wizard(Menu& menu, const Profile& profile) {
    // «Новый сценарий» — последняя строка: список — до конца.
    menu.key({.key = Key::PageDown, .time = kLater});
    const int row = new_row(profile) - menu.list_scroll();
    menu.click(click_at(center(menu_row(row, kLater))));
    menu.click(click_at(center(menu_row(row, kLater))));
}

TEST_F(MenuTest, WizardStepsAnswersAndKeys) {
    open_wizard(menu_, profile_);
    ASSERT_EQ(menu_.panel(), Panel::Wizard);
    EXPECT_EQ(menu_.wizard().step(), WizardStep::Skill);
    menu_.click(click_at(center(wizard_answer(static_cast<int>(Skill::Tracking)))));
    EXPECT_EQ(menu_.wizard().skill(), Skill::Tracking);
    menu_.click(click_at(center(wizard_button(WizardButton::Next))));
    EXPECT_EQ(menu_.wizard().step(), WizardStep::Setting);
    menu_.key({.key = Key::Enter, .time = kLater});
    EXPECT_EQ(menu_.wizard().step(), WizardStep::Targets);
    menu_.key({.key = Key::Backspace, .time = kLater});
    EXPECT_EQ(menu_.wizard().step(), WizardStep::Setting);
    menu_.click(click_at(center(wizard_button(WizardButton::Back))));
    EXPECT_EQ(menu_.wizard().step(), WizardStep::Skill);
    EXPECT_EQ(menu_.panel(), Panel::Wizard) << "«Назад» на шаге 2 — к первому";
    // Вкладка — к шагу; строка «−»/«+» и переключатель.
    menu_.click(click_at(center(wizard_step_tab(static_cast<int>(WizardStep::Targets)))));
    ASSERT_EQ(menu_.wizard().step(), WizardStep::Targets);
    const std::vector<WizardRow> rows = menu_.wizard().rows();
    const auto size = std::ranges::find(rows, WizardRow{OptionRow::Size});
    ASSERT_NE(size, rows.end());
    const int r = static_cast<int>(size - rows.begin());
    const int before = menu_.wizard().options().target_size;
    menu_.click(click_at(center(wizard_plus(r))));
    EXPECT_EQ(menu_.wizard().options().target_size, before + kTargetSizeStep);
    menu_.click(click_at(center(wizard_minus(r))));
    EXPECT_EQ(menu_.wizard().options().target_size, before);
    const bool grows = menu_.wizard().options().grows;
    menu_.click(click_at(center(wizard_row(0))));  // «Появление»
    EXPECT_NE(menu_.wizard().options().grows, grows);
    // На последнем шаге Enter — ничего: «Начать» — щелчком.
    menu_.click(click_at(center(wizard_step_tab(static_cast<int>(WizardStep::Harder)))));
    menu_.key({.key = Key::Enter, .time = kLater});
    EXPECT_EQ(menu_.wizard().step(), WizardStep::Harder);
    EXPECT_EQ(menu_.panel(), Panel::Wizard);
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_EQ(profile_.scenarios.size(), builtin_scenarios().size()) << "без записи";
    // Открыт снова — с первого шага и «Попадания».
    open_wizard(menu_, profile_);
    EXPECT_EQ(menu_.wizard().step(), WizardStep::Skill);
    EXPECT_EQ(menu_.wizard().skill(), Skill::Hit);
}

TEST_F(MenuTest, WizardStartSavesScenarioAndRunsIt) {
    open_wizard(menu_, profile_);
    menu_.click(click_at(center(wizard_step_tab(static_cast<int>(WizardStep::Success)))));
    menu_.click(click_at(center(wizard_answer(1))));  // точность
    menu_.click(click_at(center(wizard_button(WizardButton::Next))));
    ASSERT_TRUE(menu_.wizard().last());
    menu_.click(click_at(center(wizard_row(0))));  // разминка
    ASSERT_TRUE(menu_.wizard().warmup());
    const std::vector<Stage> stages = menu_.wizard().stages();
    menu_.take_requests();
    const std::optional<RunPlan> plan =
        menu_.click(click_at(center(wizard_button(WizardButton::Next))));
    ASSERT_TRUE(plan.has_value());
    EXPECT_EQ(plan.value_or(RunPlan{}), stages);
    ASSERT_EQ(profile_.scenarios.size(), builtin_scenarios().size() + 1);
    const Scenario& made = profile_.scenarios.back();
    EXPECT_EQ(made.name, "Попадание");
    EXPECT_EQ(made.stages, stages);
    EXPECT_NE(made.id, 0) << "номер выдан";
    EXPECT_EQ(menu_.selected(), new_row(profile_) - 1);
    EXPECT_EQ(menu_.run_scenario(), made.id);
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1);
    // Ещё раз — имя без повторов.
    open_wizard(menu_, profile_);
    menu_.click(click_at(center(wizard_step_tab(static_cast<int>(WizardStep::Harder)))));
    menu_.click(click_at(center(wizard_button(WizardButton::Next))));
    EXPECT_EQ(profile_.scenarios.back().name, "Попадание 2");
}

TEST_F(MenuTest, WizardToEditorIsANewStudioTab) {
    open_wizard(menu_, profile_);
    menu_.click(click_at(center(wizard_answer(static_cast<int>(Skill::Peek)))));
    menu_.click(click_at(center(wizard_step_tab(static_cast<int>(WizardStep::Harder)))));
    menu_.click(click_at(center(wizard_row(0))));  // разминка
    const std::vector<Stage> stages = menu_.wizard().stages();
    // «В редактор» — новым своим во вкладке «Конструктора» (D-110).
    menu_.click(click_at(center(wizard_button(WizardButton::Editor))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    ASSERT_EQ(profile_.scenarios.size(), builtin_scenarios().size() + 1);
    EXPECT_EQ(profile_.scenarios.back().name, "Выглядывание 2") << "«Выглядывание» уже есть";
    EXPECT_EQ(profile_.scenarios.back().stages, stages);
    EXPECT_EQ(menu_.studio().studio().scenario()->id, profile_.scenarios.back().id);
    // Мастер из меню: Esc — к меню.
    menu_.key({.key = Key::Escape, .time = kLater});
    open_wizard(menu_, profile_);
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
}

TEST_F(MenuTest, WizardCannotStartWhenListIsFull) {
    open_wizard(menu_, profile_);
    ASSERT_EQ(menu_.panel(), Panel::Wizard);
    EXPECT_TRUE(menu_.wizard_can_start());
    while (static_cast<int>(profile_.scenarios.size()) < kMaxScenarios)
        profile_.scenarios.push_back(profile_.scenarios.front());
    EXPECT_FALSE(menu_.wizard_can_start());
    menu_.click(click_at(center(wizard_step_tab(static_cast<int>(WizardStep::Harder)))));
    EXPECT_EQ(menu_.click(click_at(center(wizard_button(WizardButton::Next)))), std::nullopt);
    EXPECT_EQ(static_cast<int>(profile_.scenarios.size()), kMaxScenarios);
    EXPECT_EQ(menu_.panel(), Panel::Wizard);
}

TEST_F(MenuTest, DeletingInStudioKeepsMenuSelectionValid) {
    const int last = new_row(profile_) - 1;  // «Вертикаль»
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(menu_row_edit(to_row(menu_, last), kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    const int id = menu_.studio().studio().scenario()->id;
    // «Удалить» в «Сценариях» — со вторым щелчком (D-110).
    const auto del = [&] {
        const StudioScreen& st = menu_.studio();
        const ListView v = st.lists().scenarios_view(st.content_of(DockWindow::Scenarios).value(),
                                                     st.studio(), st.measure());
        const auto it =
            std::ranges::find(v.buttons, ListButton::Delete, &std::pair<ListButton, Rect>::first);
        return click_at(center(it->second));
    };
    menu_.click(del());
    menu_.click(del());
    EXPECT_EQ(find_scenario(profile_, id), nullptr);
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_EQ(menu_.selected(), last - 1) << "не «Новый сценарий», а сценарий перед ним";
    EXPECT_EQ(profile_.selected, last - 1);
    EXPECT_EQ(profile_.scenarios.back().name, "Стрейф");
}

TEST_F(MenuTest, EmptyListShowsOnlyNewRow) {
    profile_.scenarios.clear();
    profile_.pinned.clear();
    profile_.selected = 0;
    menu_.set_profile_number(1);
    EXPECT_EQ(menu_.selected(), 0);
    EXPECT_EQ(menu_.selected_options(), MeasureOptions{});
    EXPECT_EQ(menu_.click(click_at(center(menu_row(0, kLater)))), std::nullopt);
    EXPECT_EQ(menu_.panel(), Panel::Wizard) << "первая строка — «Новый сценарий»";
    menu_.key({.key = Key::Escape, .time = kLater});
    menu_.click(click_at(center(menu_row(1, kLater))));
    EXPECT_EQ(menu_.panel(), Panel::Studio) << "вторая — «+ Из каталога»";
    EXPECT_EQ(menu_.studio().focus(), DockWindow::Presets);
}

TEST_F(MenuTest, LongListScrollsByWheelKeysAndBar) {
    for (int i = 0; i < 10; ++i)
        add_pinned(profile_, builtin_scenario(1));
    const int rows = new_row(profile_) + 2;  // 27: и «Новый сценарий», «+ Из каталога»
    const int max = rows - kMenuRows;
    menu_.wheel({.y = -2, .time = kLater});
    EXPECT_EQ(menu_.list_scroll(), 2);
    // Наведение и выбор — строка с учётом прокрутки.
    menu_.hover(center(menu_row(0, kLater)), kLater);
    EXPECT_EQ(menu_.hovered(), 2);
    menu_.click(click_at(center(menu_row(0, kLater))));
    EXPECT_EQ(menu_.selected(), 2);
    menu_.key({.key = Key::PageDown, .time = kLater});
    EXPECT_EQ(menu_.list_scroll(), 2 + kMenuRows);
    menu_.key({.key = Key::PageDown, .time = kLater});
    EXPECT_EQ(menu_.list_scroll(), max);
    menu_.key({.key = Key::Down, .time = kLater});
    EXPECT_EQ(menu_.list_scroll(), max);
    menu_.key({.key = Key::Up, .time = kLater});
    EXPECT_EQ(menu_.list_scroll(), max - 1);
    // Полоса справа от строк: верх — начало, низ — конец.
    const Rect track = menu_track();
    EXPECT_GT(track.x1, menu_row(0, kLater).x2);
    menu_.click(click_at({center(track).x, static_cast<double>(track.y1)}));
    EXPECT_EQ(menu_.list_scroll(), 0);
    menu_.click(click_at({center(track).x, static_cast<double>(track.y2)}));
    EXPECT_EQ(menu_.list_scroll(), max);
    // Предпоследняя видимая строка — «Новый сценарий»: выбрать, затем
    // мастер (D-101).
    menu_.click(click_at(center(menu_row(kMenuRows - 2, kLater))));
    EXPECT_EQ(menu_.selected(), rows - 2);
    menu_.click(click_at(center(menu_row(kMenuRows - 2, kLater))));
    EXPECT_EQ(menu_.panel(), Panel::Wizard);
}

TEST_F(MenuTest, CatalogRowAndSettingsOpenStudioPresets) {
    // Каталог (D-105): «+ Из каталога» — последняя строка списка, щелчок —
    // «Конструктор» с окном «Предустановленные» (D-110); свёрнутое —
    // развёрнуто.
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(menu_row(to_row(menu_, new_row(profile_) + 1), kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    EXPECT_EQ(menu_.studio().focus(), DockWindow::Presets);
    EXPECT_EQ(menu_.selected(), 1) << "строка каталога не выбирается";
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
    // Из настроек — так же.
    const StudioView v = menu_.studio().view();
    (void)v;
    menu_.click(click_at(center(mini_button(MiniButton::Settings))));
    menu_.click(click_at(center(settings_builtins())));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    EXPECT_EQ(menu_.studio().focus(), DockWindow::Presets);
}

TEST_F(MenuTest, StudioButtonIsOutsideTheList) {
    // «Конструктор» (D-109) — под строками, вне прокрутки: список листается,
    // кнопка — на месте; вкладки — как были.
    EXPECT_GT(kMenuStudio.y1, menu_row(kMenuRows - 1, kLater).y2);
    EXPECT_LE(kMenuStudio.y2, kDescription.y1);
    menu_.wheel({.y = -3, .time = kLater});
    ASSERT_GT(menu_.list_scroll(), 0);
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(kMenuStudio)));
    EXPECT_EQ(menu_.panel(), Panel::Studio);
    EXPECT_EQ(menu_.studio().studio().tab_count(), 0);
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_EQ(menu_.selected(), 1);
}

class MenuRowMenuTest : public MenuTest {
protected:
    MenuRowMenuTest() { menu_.set_field({.w = 1000, .h = 700}); }

    void right(int row) {
        menu_.click(click_at(center(menu_row(row, kLater)), kLater, MouseButton::Right));
    }
    void command(RowCommand c) {
        const std::optional<Menu::RowMenu>& m = menu_.row_menu();
        ASSERT_TRUE(m.has_value());
        menu_.click(click_at(center(row_menu_item(m->at, static_cast<int>(c)))));
    }
};

TEST_F(MenuRowMenuTest, UpAndDownMoveThePinnedRow) {
    // Правой кнопкой по строке — она выбрана, у курсора — её меню (D-109).
    right(2);
    ASSERT_TRUE(menu_.row_menu().has_value());
    EXPECT_EQ(menu_.row_menu()->row, 2);
    EXPECT_EQ(menu_.selected(), 2);
    const int id = profile_.pinned[2];
    menu_.take_requests();
    command(RowCommand::Up);
    EXPECT_FALSE(menu_.row_menu().has_value());
    EXPECT_EQ(profile_.pinned[1], id);
    EXPECT_EQ(menu_.selected(), 1) << "выбран — тот же сценарий";
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1);
    // У первой «Выше» бледное: щелчок — ничего, меню открыто.
    right(0);
    EXPECT_FALSE(menu_.row_command_enabled(RowCommand::Up));
    EXPECT_TRUE(menu_.row_command_enabled(RowCommand::Down));
    const std::vector<int> before = profile_.pinned;
    command(RowCommand::Up);
    EXPECT_TRUE(menu_.row_menu().has_value());
    EXPECT_EQ(profile_.pinned, before);
    command(RowCommand::Down);
    EXPECT_EQ(profile_.pinned[1], before[0]);
    // У последней — «Ниже» бледное.
    right(to_row(menu_, menu_.pins() - 1));
    EXPECT_FALSE(menu_.row_command_enabled(RowCommand::Down));
}

TEST_F(MenuRowMenuTest, UnpinKeepsTheScenario) {
    const int pins = menu_.pins();
    right(0);
    const int gone = profile_.pinned[0];
    menu_.take_requests();
    command(RowCommand::Unpin);
    EXPECT_EQ(menu_.pins(), pins - 1);
    EXPECT_FALSE(is_pinned(profile_, gone));
    EXPECT_NE(find_scenario(profile_, gone), nullptr) << "свой — в профиле";
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1);
    EXPECT_LE(menu_.selected(), menu_.pins());
}

TEST_F(MenuRowMenuTest, OpenInStudio) {
    // Свой — его вкладкой.
    right(3);
    const int own = profile_.pinned[3];
    command(RowCommand::Studio);
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    ASSERT_NE(menu_.studio().studio().scenario(), nullptr);
    EXPECT_EQ(menu_.studio().studio().scenario()->id, own);
    menu_.key({.key = Key::Escape, .time = kLater});
    ASSERT_EQ(menu_.panel(), Panel::None);
    // Предустановленный не правится (D-109) — его запись в
    // «Предустановленных», без новой вкладки.
    pin(profile_, preset_id(3));
    right(to_row(menu_, menu_.pins() - 1));
    command(RowCommand::Studio);
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    EXPECT_EQ(menu_.studio().focus(), DockWindow::Presets);
    EXPECT_EQ(menu_.studio().lists().entry(), 3);
    EXPECT_EQ(menu_.studio().studio().tab_count(), 1);
}

TEST_F(MenuRowMenuTest, ClosesByEscapeAndClickNotOnNewRow) {
    // «Новый сценарий» — не закреплённый: меню нет.
    right(to_row(menu_, new_row(profile_)));
    EXPECT_FALSE(menu_.row_menu().has_value());
    right(to_row(menu_, 1));
    ASSERT_TRUE(menu_.row_menu().has_value());
    // Esc — закрыть только меню, не спрашивать о выходе.
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_FALSE(menu_.row_menu().has_value());
    EXPECT_FALSE(menu_.quit_asked());
    // Щелчок мимо — закрыть, дальше не идёт: ни замера, ни эффектов.
    right(1);
    ASSERT_TRUE(menu_.row_menu().has_value());
    const bool effects = profile_.settings.menu_effects;
    EXPECT_EQ(menu_.click(click_at(center(kPlate))), std::nullopt);
    EXPECT_FALSE(menu_.row_menu().has_value());
    EXPECT_EQ(menu_.click(click_at({5, 5})), std::nullopt);
    EXPECT_NE(profile_.settings.menu_effects, effects) << "следующий щелчок — уже меню";
    // Колёсико — тоже закрывает.
    right(1);
    menu_.wheel({.y = -1, .time = kLater});
    EXPECT_FALSE(menu_.row_menu().has_value());
}

TEST_F(MenuTest, SelectedScenarioIsScrolledIntoView) {
    for (int i = 0; i < 10; ++i)
        add_pinned(profile_, builtin_scenario(1));
    profile_.selected = 15;
    const Menu menu(profile_, 1, false);
    EXPECT_EQ(menu.selected(), 15);
    EXPECT_EQ(menu.list_scroll(), 15 - kMenuRows + 1);
}

TEST_F(MenuTest, HistorySetsRowAsksForItsReplay) {
    // «История» → «Все наборы» (D-90): два набора, свежий — сверху (D-38).
    RunRecord classic;
    classic.summary.options = preset_options(1, {});
    classic.summary.score = 100;
    RunRecord flick = classic;
    flick.summary.options = preset_options(4, {});
    profile_.runs = {classic, flick};
    menu_.click(click_at(center(mini_button(MiniButton::History))));
    ASSERT_EQ(menu_.panel(), Panel::History);
    EXPECT_FALSE(menu_.history_sets()) << "открыта — на замерах";
    menu_.take_requests();
    menu_.click(click_at(center(history_row(1))));
    EXPECT_TRUE(menu_.take_requests().empty()) << "строка замера реплея не просит";
    menu_.click(click_at(center(history_tab(1))));
    ASSERT_TRUE(menu_.history_sets());
    menu_.click(click_at(center(history_row(1))));
    const std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* play = std::get_if<PlayReplay>(&requests.front());
    ASSERT_NE(play, nullptr);
    EXPECT_EQ(play->options, classic.summary.options) << "вторая строка — набор постарше";
    EXPECT_EQ(menu_.panel(), Panel::History) << "реплей просит программу, панель открыта";
    // Строка без набора — ничего; вне панели — закрыть.
    menu_.click(click_at(center(history_row(2))));
    EXPECT_TRUE(menu_.take_requests().empty());
    EXPECT_EQ(menu_.panel(), Panel::History);
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::None);
    menu_.click(click_at(center(mini_button(MiniButton::History))));
    EXPECT_FALSE(menu_.history_sets()) << "открыта заново — с замеров";
}

TEST_F(MenuTest, ScenarioPageFromStarAndPlateRecord) {
    // Страница сценария (D-90): «★» в строке — его страница, он и выбран;
    // «▶» — реплей рекорда, если рекорд есть; Esc — в меню.
    EXPECT_EQ(menu_.click(click_at(center(menu_row_page(1, kLater)))), std::nullopt);
    ASSERT_EQ(menu_.panel(), Panel::Scenario);
    EXPECT_EQ(menu_.page_scenario(), profile_.scenarios[1].id) << "номер сценария (D-109)";
    EXPECT_EQ(menu_.selected(), 1);
    menu_.take_requests();
    menu_.click(click_at(center(page_replay())));
    EXPECT_TRUE(menu_.take_requests().empty()) << "замеров нет — рекорда нет";
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_FALSE(menu_.quit_asked());

    RunRecord classic;
    classic.summary.options = main_options(profile_.scenarios[1]);
    classic.summary.score = 100;
    profile_.runs = {classic};
    // Рекорд на плашке — страница выбранного; мимо него плашка — замер.
    EXPECT_EQ(menu_.click(click_at(center(plate_record()))), std::nullopt);
    ASSERT_EQ(menu_.panel(), Panel::Scenario);
    EXPECT_EQ(menu_.page_scenario(), profile_.scenarios[1].id);
    menu_.click(click_at(center(page_replay())));
    const std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* play = std::get_if<PlayReplay>(&requests.front());
    ASSERT_NE(play, nullptr);
    EXPECT_EQ(play->options, main_options(profile_.scenarios[1]));
    // Щелчок по панели — ничего; вне неё — в меню, сценарий под ней не
    // запускается.
    EXPECT_EQ(menu_.click(click_at(center(menu_row(1, kLater)))), std::nullopt);
    EXPECT_EQ(menu_.panel(), Panel::Scenario);
    EXPECT_EQ(menu_.click(click_at({5, 5})), std::nullopt);
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_EQ(menu_.click(click_at({kPlate.x1 + 20.0, kPlate.y1 + 20.0})),
              profile_.scenarios[1].stages);
}

// Полка реплеев для меню (D-95): каталог сценария id — заданный тестом.
class FakeShelf final : public ReplayShelf {
public:
    [[nodiscard]] ScenarioReplays replays_of(int id) const override {
        return id == id_ ? replays_ : ScenarioReplays{};
    }
    int id_ = 0;
    ScenarioReplays replays_;
};

LocalTime hour_of(int hour) {
    return {.year = 2026, .month = 10, .day = 20, .hour = hour, .minute = 0, .second = 0};
}

TEST_F(MenuTest, ExportFromPageImportFromSettings) {
    // «Экспорт» на странице — запрос с номером сценария; «Импорт…» в
    // настройках — запрос диалога; импортированный — в конец, закреплён и
    // выбран (D-97, D-109).
    menu_.click(click_at(center(menu_row_page(2, kLater))));
    menu_.take_requests();
    menu_.click(click_at(center(page_export())));
    std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    EXPECT_EQ(std::get<ExportScenario>(requests.front()).scenario, profile_.scenarios[2].id);
    menu_.key({.key = Key::Escape, .time = kLater});
    menu_.click(click_at(center(mini_button(MiniButton::Settings))));
    menu_.click(click_at(center(settings_import())));
    EXPECT_EQ(count<ImportScenario>(menu_.take_requests()), 1);
    const std::size_t size = profile_.scenarios.size();
    Scenario s{.name = "Чужой",
               .stages = {stage_of(preset_options(4, {}))},
               .builtin = 4,
               .adapt = {},
               .about = {}};
    s.id = 3;
    ASSERT_TRUE(menu_.import_scenario(s));
    ASSERT_EQ(profile_.scenarios.size(), size + 1);
    EXPECT_FALSE(profile_.scenarios.back().builtin.has_value()) << "импорт — не встроенный";
    EXPECT_GT(profile_.scenarios.back().id, static_cast<int>(size)) << "номер — новый";
    EXPECT_EQ(menu_.selected(), static_cast<int>(size));
    EXPECT_EQ(profile_.selected, static_cast<int>(size));
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1);
    profile_.scenarios.resize(kMaxScenarios, profile_.scenarios.back());
    EXPECT_FALSE(menu_.import_scenario(s)) << "список полон";
}

TEST_F(MenuTest, PageOfCompositeScenarioSwitchesSets) {
    // Составной сценарий (D-97): статистика страницы — набора, выбранного
    // «◀»/«▶» по кругу; у простого «◀»/«▶» нет — набор один.
    Scenario& s = profile_.scenarios[1];
    Stage second = stage_of(preset_options(0, {}));
    second.variants.push_back(preset_options(4, {}));
    s.stages.push_back(second);
    menu_.click(click_at(center(menu_row_page(1, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Scenario);
    EXPECT_EQ(menu_.page_options(), main_options(s));
    menu_.click(click_at(center(page_set_next())));
    EXPECT_EQ(menu_.page_set(), 1);
    EXPECT_EQ(menu_.page_options(), preset_options(0, {}));
    menu_.click(click_at(center(page_set_prev())));
    menu_.click(click_at(center(page_set_prev())));
    EXPECT_EQ(menu_.page_set(), 2) << "по кругу";
    EXPECT_EQ(menu_.page_options(), preset_options(4, {}));
    EXPECT_EQ(menu_.panel(), Panel::Scenario);
    // Замеры страницы — набора страницы.
    RunRecord flick;
    flick.summary.options = preset_options(4, {});
    RunRecord classic;
    classic.summary.options = main_options(s);
    profile_.runs = {flick, classic, flick};
    EXPECT_EQ(menu_.page_runs(), (std::vector<std::size_t>{2, 0}));
    // Открыта заново — с главного набора.
    menu_.key({.key = Key::Escape, .time = kLater});
    menu_.click(click_at(center(menu_row_page(1, kLater))));
    EXPECT_EQ(menu_.page_set(), 0);
    // Простой: «▶» набора — мимо, страница открыта.
    menu_.key({.key = Key::Escape, .time = kLater});
    menu_.click(click_at(center(menu_row_page(2, kLater))));
    menu_.click(click_at(center(page_set_next())));
    EXPECT_EQ(menu_.page_set(), 0);
    EXPECT_EQ(menu_.panel(), Panel::Scenario);
}

TEST_F(MenuTest, PageRunReplaysFavoritesAndKeep) {
    // Реплеи сценария на его странице (D-95): у замера с реплеем «▶» и
    // «☆/★»; «Избранные» — замеры избранных реплеев; «Хранить последних» —
    // шагом 5 в 0…100.
    const Scenario& classic = profile_.scenarios[1];
    for (const int hour : {9, 10, 11}) {
        RunRecord r;
        r.when = hour_of(hour);
        r.summary.options = main_options(classic);
        profile_.runs.push_back(r);
    }
    FakeShelf shelf;
    shelf.id_ = classic.id;
    shelf.replays_ =
        scenario_replays({"last_20261020-110000.replay", "fav_20261020-090000.replay"});
    menu_.set_replay_shelf(&shelf);
    menu_.click(click_at(center(menu_row_page(1, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Scenario);
    menu_.take_requests();
    ASSERT_EQ(menu_.page_runs(), (std::vector<std::size_t>{2, 1, 0})) << "свежие сверху";
    // Строка 0 — замер 11:00 с реплеем: «▶» и «☆».
    menu_.click(click_at(center(page_run_play(0))));
    std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* play = std::get_if<PlayRunReplay>(&requests.front());
    ASSERT_NE(play, nullptr);
    EXPECT_EQ(play->scenario, classic.id);
    EXPECT_EQ(play->when, hour_of(11));
    menu_.click(click_at(center(page_run_star(0))));
    requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* star = std::get_if<ToggleFavorite>(&requests.front());
    ASSERT_NE(star, nullptr);
    EXPECT_EQ(star->when, hour_of(11));
    EXPECT_EQ(star->keep, kDefaultReplayKeep);
    // Строка 1 — замер 10:00 без реплея: «▶» там нет.
    menu_.click(click_at(center(page_run_play(1))));
    EXPECT_TRUE(menu_.take_requests().empty());
    // «Избранные» — только замер 9:00.
    menu_.click(click_at(center(page_filter(1))));
    EXPECT_TRUE(menu_.page_favorites());
    EXPECT_EQ(menu_.page_runs(), (std::vector<std::size_t>{0}));
    menu_.click(click_at(center(page_run_play(0))));
    requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    ASSERT_NE(std::get_if<PlayRunReplay>(&requests.front()), nullptr);
    EXPECT_EQ(std::get_if<PlayRunReplay>(&requests.front())->when, hour_of(9));
    menu_.click(click_at(center(page_filter(0))));
    EXPECT_FALSE(menu_.page_favorites());
    // «Хранить последних»: «+» — 25, запись и вытеснение; у края — ничего.
    menu_.click(click_at(center(page_keep_plus())));
    EXPECT_EQ(profile_.scenarios[1].keep, kDefaultReplayKeep + kReplayKeepStep);
    requests = menu_.take_requests();
    EXPECT_EQ(count<SaveProfile>(requests), 1);
    ASSERT_EQ(count<KeepReplays>(requests), 1);
    for (int i = 0; i < 10; ++i)
        menu_.click(click_at(center(page_keep_minus())));
    EXPECT_EQ(profile_.scenarios[1].keep, 0);
    menu_.take_requests();
    menu_.click(click_at(center(page_keep_minus())));
    EXPECT_TRUE(menu_.take_requests().empty()) << "меньше нуля — нет";
    // Открыта заново — «Все».
    menu_.key({.key = Key::Escape, .time = kLater});
    menu_.click(click_at(center(page_filter(1))));
    menu_.click(click_at(center(menu_row_page(1, kLater))));
    EXPECT_FALSE(menu_.page_favorites());
}

TEST_F(MenuTest, RunScenarioIsThePlayedOne) {
    // Сценарий замера (D-95): из списка — выбранный; «Начать» в
    // «Конструкторе» — сценарий вкладки.
    const int classic = profile_.scenarios[1].id;
    menu_.click(click_at(center(menu_row(1, kLater - kEntered))));
    ASSERT_TRUE(menu_.click(click_at(center(menu_row(1, kLater)))).has_value());
    EXPECT_EQ(menu_.run_scenario(), classic);
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(menu_row_edit(2, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    const StudioView v = menu_.studio().view();
    const auto start = std::ranges::find(v.buttons, StudioButton::Start, &StudioButtonView::button);
    ASSERT_TRUE(menu_.click(click_at(center(start->rect))).has_value());
    EXPECT_EQ(menu_.run_scenario(), profile_.scenarios[2].id);
}

TEST_F(MenuTest, ChangedParamsAndDeletionReachTheReplays) {
    // Другие параметры — ScenarioChanged с ушедшими при выходе из
    // «Конструктора» (D-95, D-110); удаление — ScenarioDeleted (D-87).
    const int classic = profile_.scenarios[1].id;
    const MeasureOptions old = main_options(profile_.scenarios[1]);
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(menu_row_edit(1, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    StudioState st = menu_.studio().studio().state();
    st.stages.front().variants.front().target_size += 2;
    ASSERT_TRUE(menu_.studio().studio().apply(st));
    menu_.take_requests();
    menu_.key({.key = Key::Escape, .time = kLater});
    std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(count<ScenarioChanged>(requests), 1);
    for (const MenuRequest& r : requests)
        if (const auto* c = std::get_if<ScenarioChanged>(&r)) {
            EXPECT_EQ(c->scenario, classic);
            EXPECT_EQ(c->gone, std::vector<MeasureOptions>{old});
        }
    // Имя поменялось, параметры те же — не смена.
    menu_.click(click_at(center(menu_row_edit(1, kLater))));
    st = menu_.studio().studio().state();
    st.name += "x";
    menu_.studio().studio().apply(st);
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(count<ScenarioChanged>(menu_.take_requests()), 0);
    // Удаление — с каталогом реплеев.
    menu_.click(click_at(center(menu_row_edit(1, kLater))));
    menu_.take_requests();
    menu_.studio().studio().remove(classic);
    requests = menu_.take_requests();
    ASSERT_EQ(count<ScenarioDeleted>(requests), 1);
    for (const MenuRequest& r : requests) {
        if (const auto* d = std::get_if<ScenarioDeleted>(&r)) {
            EXPECT_EQ(d->scenario, classic);
        }
    }
}

TEST_F(MenuTest, PageSetsAndHistoryScrollLikeHelp) {
    // 12 наборов «Классики» разного размера цели: в «Всех наборах» — 8,
    // остальные листаются (D-38, D-39, D-90); 12 замеров в «Истории» —
    // видно 8; 14 замеров сценария на его странице — видно 12.
    for (int i = 0; i < 12; ++i) {
        RunRecord r;
        r.summary.options = preset_options(1, {.target_size = 20 + 2 * i});
        profile_.runs.push_back(r);
    }
    const std::vector<ComboStats> all = all_combo_stats(profile_.runs, 50);
    ASSERT_EQ(all.size(), 12U);
    menu_.click(click_at(center(mini_button(MiniButton::History))));
    menu_.click(click_at(center(history_tab(1))));
    ASSERT_TRUE(menu_.history_sets());
    menu_.key({.key = Key::PageDown, .time = kLater});
    EXPECT_EQ(menu_.history_scroll(), 12 - kHistoryRows) << "до последнего набора, не дальше";
    menu_.wheel({.y = 1, .time = kLater});  // от себя — к свежим
    EXPECT_EQ(menu_.history_scroll(), 12 - kHistoryRows - 1);
    menu_.key({.key = Key::Down, .time = kLater});
    menu_.take_requests();
    menu_.click(click_at(center(history_row(0))));
    const std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* play = std::get_if<PlayReplay>(&requests.front());
    ASSERT_NE(play, nullptr);
    EXPECT_EQ(play->options, all.at(12 - kHistoryRows).options)
        << "первая видимая строка — набор после пролистанных";
    menu_.click(click_at(center(history_tab(0))));
    EXPECT_EQ(menu_.history_scroll(), 0) << "другая вкладка — со свежих";
    menu_.key({.key = Key::Escape, .time = kLater});

    profile_.runs.clear();
    for (int i = 0; i < 14; ++i) {
        RunRecord r;
        r.summary.options = main_options(profile_.scenarios[1]);
        profile_.runs.push_back(r);
    }
    menu_.click(click_at(center(menu_row_page(1, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Scenario);
    menu_.key({.key = Key::PageDown, .time = kLater});
    EXPECT_EQ(menu_.page_scroll(), 14 - kPageRows);
    menu_.wheel({.y = 1, .time = kLater});
    EXPECT_EQ(menu_.page_scroll(), 14 - kPageRows - 1);
    menu_.key({.key = Key::PageUp, .time = kLater});
    EXPECT_EQ(menu_.page_scroll(), 0);
    EXPECT_EQ(menu_.panel(), Panel::Scenario) << "клавиши листают, а не закрывают";
    menu_.key({.key = Key::Escape, .time = kLater});

    profile_.runs.resize(12);
    menu_.click(click_at(center(mini_button(MiniButton::History))));
    ASSERT_EQ(menu_.panel(), Panel::History);
    menu_.key({.key = Key::PageDown, .time = kLater});
    EXPECT_EQ(menu_.history_scroll(), 12 - kHistoryRows);
    menu_.key({.key = Key::Up, .time = kLater});
    EXPECT_EQ(menu_.history_scroll(), 12 - kHistoryRows - 1);
    menu_.wheel({.y = -3, .time = kLater});
    EXPECT_EQ(menu_.history_scroll(), 12 - kHistoryRows);
    menu_.key({.key = Key::PageUp, .time = kLater});
    EXPECT_EQ(menu_.history_scroll(), 0);
    EXPECT_EQ(menu_.panel(), Panel::History) << "клавиши листают, а не закрывают";
}

TEST_F(MenuTest, HelpScrollsByArrowsWheelAndBar) {
    menu_.click(click_at(center(mini_button(MiniButton::Help))));
    ASSERT_EQ(menu_.panel(), Panel::Help);
    EXPECT_EQ(menu_.help_scroll(), 0);
    ASSERT_GT(kHelpMaxScroll, 0) << "справка длиннее панели — есть что листать";
    menu_.key({.key = Key::Up, .time = kLater});
    EXPECT_EQ(menu_.help_scroll(), 0) << "выше начала не листается";
    menu_.key({.key = Key::Down, .time = kLater});
    menu_.key({.key = Key::Down, .time = kLater});
    EXPECT_EQ(menu_.help_scroll(), 2);
    menu_.wheel({.y = -1, .time = kLater});  // к себе — вниз, три строки
    EXPECT_EQ(menu_.help_scroll(), 5);
    menu_.wheel({.y = 1, .time = kLater});
    EXPECT_EQ(menu_.help_scroll(), 2);
    // Страниц — с запасом: справка растёт, а ниже конца не листается.
    for (int i = 0; i <= kHelpMaxScroll / kHelpVisibleLines + 1; ++i)
        menu_.key({.key = Key::PageDown, .time = kLater});
    EXPECT_EQ(menu_.help_scroll(), kHelpMaxScroll) << "ниже конца не листается";
    menu_.key({.key = Key::PageUp, .time = kLater});
    EXPECT_EQ(menu_.help_scroll(), std::max(0, kHelpMaxScroll - kHelpVisibleLines));
    menu_.key({.key = Key::PageDown, .time = kLater});
    // Полоса: щелчок по верху — к началу, по низу — к концу.
    const Rect track = help_track();
    menu_.click(click_at({center(track).x, static_cast<double>(track.y1)}));
    EXPECT_EQ(menu_.help_scroll(), 0);
    menu_.click(click_at({center(track).x, static_cast<double>(track.y2)}));
    EXPECT_EQ(menu_.help_scroll(), kHelpMaxScroll);
    // Щелчок по тексту справки её не закрывает; вне панели и Esc — закрывают.
    menu_.click(click_at(center(help_panel())));
    EXPECT_EQ(menu_.panel(), Panel::Help);
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::None);
    menu_.click(click_at(center(mini_button(MiniButton::Help))));
    EXPECT_EQ(menu_.help_scroll(), 0) << "открыта заново — с начала";
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
}

TEST_F(MenuTest, HelpThumbFollowsCursorWhileLeftHeld) {
    menu_.click(click_at(center(mini_button(MiniButton::Help))));
    const Rect track = help_track();
    const double x = center(track).x;
    menu_.drag({x, static_cast<double>(track.y2)}, true);
    EXPECT_EQ(menu_.help_scroll(), 0) << "ЛКМ нажата не на полосе — не тянется";
    menu_.click(click_at({x, static_cast<double>(track.y1)}));
    menu_.drag({x, center(track).y}, true);
    EXPECT_EQ(menu_.help_scroll(), (kHelpMaxScroll + 1) / 2);
    menu_.drag({x + 200, static_cast<double>(track.y2 + 100)}, true);
    EXPECT_EQ(menu_.help_scroll(), kHelpMaxScroll) << "курсор ушёл с полосы — тянется дальше";
    menu_.drag({x, static_cast<double>(track.y1)}, false);
    EXPECT_EQ(menu_.help_scroll(), kHelpMaxScroll) << "ЛКМ отпущена — ползунок стоит";
    menu_.drag({x, static_cast<double>(track.y1)}, true);
    EXPECT_EQ(menu_.help_scroll(), kHelpMaxScroll) << "новое нажатие — только щелчком по полосе";
}

TEST_F(MenuTest, WheelOutsideHelpDoesNothing) {
    menu_.wheel({.y = -3, .time = kLater});
    menu_.key({.key = Key::Down, .time = kLater});
    EXPECT_EQ(menu_.help_scroll(), 0);
    EXPECT_EQ(menu_.panel(), Panel::None);
}

TEST_F(MenuTest, HistoryOpensClosesOutside) {
    menu_.click(click_at(center(mini_button(MiniButton::History))));
    EXPECT_EQ(menu_.panel(), Panel::History);
    EXPECT_TRUE(menu_.take_requests().empty()) << "история — уже в профиле";
    menu_.click(click_at(center(history_panel())));
    EXPECT_EQ(menu_.panel(), Panel::History);
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::None);
}

TEST_F(MenuTest, HoverDoesNotHighlightUnderPanel) {
    menu_.click(click_at(center(mini_button(MiniButton::Help))));
    menu_.hover(center(menu_row(3, kLater)), kLater);
    EXPECT_EQ(menu_.hovered(), std::nullopt) << "под панелью строки не подсвечиваются";
    EXPECT_EQ(menu_.selected(), 1);
}

TEST_F(MenuTest, CalibrationEntersNumbersAndSavesHardwareSet) {
    // Калибровка (D-89): «Калибровка» в настройках — панель ввода чисел;
    // набор по кругу листает программа: наборы — у компьютера.
    menu_.click(click_at(center(mini_button(MiniButton::Settings))));
    menu_.click(click_at(center(settings_hardware_cycle())));
    EXPECT_EQ(count<NextHardware>(menu_.take_requests()), 1);
    menu_.click(click_at(center(settings_hardware_calibrate())));
    ASSERT_EQ(menu_.panel(), Panel::Calibration);
    EXPECT_TRUE(menu_.wants_text());
    EXPECT_FALSE(menu_.can_save_hardware()) << "без имени — нельзя";
    menu_.click(click_at(center(calibration_button(CalibrationButton::Save))));
    EXPECT_EQ(menu_.panel(), Panel::Calibration);
    menu_.text({.text = "LG, G Pro", .time = kLater});
    for (int i = 0; i < 13; ++i)
        menu_.click(click_at(center(calibration_plus(kCalibrationMonitor))));
    menu_.click(click_at(center(calibration_minus(kCalibrationMonitor))));
    menu_.click(click_at(center(calibration_plus(kCalibrationMouse))));
    menu_.click(click_at(center(calibration_minus(kCalibrationMouse))));
    menu_.click(click_at(center(calibration_minus(kCalibrationMouse))));
    EXPECT_DOUBLE_EQ(menu_.calibration().monitor_ms, 6.0);
    EXPECT_DOUBLE_EQ(menu_.calibration().mouse_ms, 0.0) << "не меньше нуля";
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::Calibration) << "мимо панели — набранное не теряется";
    menu_.key({.key = Key::Enter, .time = kLater});
    std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* saved = std::get_if<SaveHardware>(&requests.front());
    ASSERT_NE(saved, nullptr);
    EXPECT_EQ(saved->set.name, "LG  G Pro") << "имя — для файлов, без запятых";
    EXPECT_DOUBLE_EQ(saved->set.monitor_ms, 6.0);
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    // Esc — назад к настройкам без записи; новая калибровка — с чистого листа.
    menu_.click(click_at(center(settings_hardware_calibrate())));
    EXPECT_TRUE(menu_.calibration().name.empty());
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    EXPECT_TRUE(menu_.take_requests().empty());
}

TEST_F(MenuTest, CalibrationByVideoUsesShotsAndFrames) {
    // Съёмка телефоном (D-89, способ 2): вкладка, «Экран съёмки» — запрос,
    // вспышки — от программы, кадры — «−»/«+», поправка — медиана.
    menu_.click(click_at(center(mini_button(MiniButton::Settings))));
    menu_.click(click_at(center(settings_hardware_calibrate())));
    menu_.click(click_at(center(calibration_tab(1))));
    EXPECT_EQ(menu_.calibration().method, HardwareMethod::Camera);
    menu_.click(click_at(center(calibration_shoot_button())));
    EXPECT_EQ(count<StartShoot>(menu_.take_requests()), 1);
    menu_.set_shots({10.0, 12.0, 11.0, std::nullopt});
    menu_.text({.text = "Телефон", .time = kLater});
    EXPECT_FALSE(menu_.can_save_hardware()) << "кадров ещё нет";
    for (int i = 0; i < 3; ++i)
        for (int k = 0; k < 8; ++k)
            menu_.click(click_at(center(calibration_shot_plus(i))));
    menu_.click(click_at(center(calibration_shot_minus(0))));
    EXPECT_EQ(menu_.shot_frames(), (std::vector<int>{7, 8, 8, 0}));
    // 7, 8, 8 кадров по 4,17 мс минус 10, 12, 11 — медиана 21,33 мс.
    EXPECT_NEAR(menu_.shot_correction().value_or(0), 8 * 1000.0 / 240 - 12.0, 1e-9);
    ASSERT_TRUE(menu_.can_save_hardware());
    menu_.click(click_at(center(calibration_button(CalibrationButton::Save))));
    std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* saved = std::get_if<SaveHardware>(&requests.front());
    ASSERT_NE(saved, nullptr);
    EXPECT_EQ(saved->set.method, HardwareMethod::Camera);
    EXPECT_DOUBLE_EQ(saved->set.monitor_ms, 21.5) << "общая поправка — на шаге 0,5 мс";
    EXPECT_DOUBLE_EQ(saved->set.mouse_ms, 0.0);
}

TEST_F(MenuTest, CalibrationBySensorNeedsRawInputAndUsesItsResult) {
    // Вторая мышь (D-89, способ 3): замер — только со своим сырым вводом;
    // монитор — из замера, мышь — «−»/«+», как в обзорах.
    menu_.click(click_at(center(mini_button(MiniButton::Settings))));
    menu_.click(click_at(center(settings_hardware_calibrate())));
    menu_.click(click_at(center(calibration_tab(2))));
    EXPECT_EQ(menu_.calibration().method, HardwareMethod::Sensor);
    menu_.take_requests();
    menu_.click(click_at(center(calibration_shoot_button())));
    EXPECT_TRUE(menu_.take_requests().empty()) << "сырого ввода нет — замера нет";
    menu_.set_sensor_available(true);
    menu_.click(click_at(center(calibration_shoot_button())));
    EXPECT_EQ(count<StartSensor>(menu_.take_requests()), 1);
    menu_.text({.text = "Мышь на экране", .time = kLater});
    EXPECT_FALSE(menu_.can_save_hardware()) << "замера ещё не было";
    menu_.set_sensor_result(std::nullopt, 12, 60);
    EXPECT_FALSE(menu_.can_save_hardware()) << "замечено мало";
    menu_.set_sensor_result(12.3, 40, 60);
    ASSERT_TRUE(menu_.can_save_hardware());
    menu_.click(click_at(center(sensor_mouse_plus())));
    menu_.click(click_at(center(sensor_mouse_plus())));
    menu_.click(click_at(center(sensor_mouse_minus())));
    EXPECT_DOUBLE_EQ(menu_.calibration().mouse_ms, 0.5);
    menu_.click(click_at(center(calibration_button(CalibrationButton::Save))));
    std::vector<MenuRequest> requests = menu_.take_requests();
    ASSERT_EQ(requests.size(), 1U);
    const auto* saved = std::get_if<SaveHardware>(&requests.front());
    ASSERT_NE(saved, nullptr);
    EXPECT_EQ(saved->set.method, HardwareMethod::Sensor);
    EXPECT_DOUBLE_EQ(saved->set.monitor_ms, 12.5) << "на шаге 0,5 мс";
    EXPECT_DOUBLE_EQ(saved->set.mouse_ms, 0.5);
    // Калибровка заново — итог прошлого замера забыт.
    menu_.click(click_at(center(settings_hardware_calibrate())));
    EXPECT_EQ(menu_.sensor_flips(), 0);
    EXPECT_FALSE(menu_.sensor_correction());
}

TEST_F(MenuTest, SettingsStepToggleResetAndClose) {
    menu_.click(click_at(center(mini_button(MiniButton::Settings))));
    ASSERT_EQ(menu_.panel(), Panel::Settings);
    menu_.click(click_at(center(settings_plus(kSettingsAverageRow))));
    EXPECT_EQ(profile_.settings.average_runs, 100);
    menu_.click(click_at(center(settings_minus(kSettingsSensitivityRow))));
    EXPECT_LT(profile_.settings.sensitivity, kDefaultSensitivity);
    menu_.click(click_at(center(settings_toggle(kSettingsSoundRow))));
    EXPECT_FALSE(profile_.settings.sound);
    // Тему по кругу листает программа: темы игрока знает она (D-44).
    menu_.click(click_at(center(settings_theme_cycle())));
    EXPECT_EQ(count<NextTheme>(menu_.take_requests()), 1);
    // Язык — тоже программа: он один на все профили (D-54).
    menu_.click(click_at(center(settings_toggle(kSettingsLanguageRow))));
    EXPECT_EQ(count<NextLanguage>(menu_.take_requests()), 1);
    EXPECT_EQ(profile_.settings.theme, "dark");
    menu_.click(click_at(center(settings_toggle(kSettingsFontRow))));
    EXPECT_EQ(profile_.settings.font, 1) << "Condensed → Mono (D-43)";
    menu_.click(click_at(center(settings_toggle(kSettingsFontRow))));
    EXPECT_EQ(profile_.settings.font, 0);
    menu_.click(click_at(center(settings_toggle(kSettingsHudRow))));
    EXPECT_FALSE(profile_.settings.hud);
    menu_.click(click_at(center(settings_toggle(kSettingsReplaysRow))));
    EXPECT_FALSE(profile_.settings.replays);
    // Эффекты меню — та же настройка, что щелчок по пустому месту (D-47).
    menu_.click(click_at(center(settings_toggle(kSettingsMenuEffectsRow))));
    EXPECT_FALSE(profile_.settings.menu_effects);
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 5);
    menu_.click(click_at(center(settings_reset())));
    EXPECT_EQ(profile_.settings.average_runs, 50);
    EXPECT_TRUE(profile_.settings.sound);
    EXPECT_TRUE(profile_.settings.hud);
    EXPECT_TRUE(profile_.settings.replays);
    EXPECT_FALSE(profile_.settings.menu_effects) << "сброс эффекты не трогает";
    EXPECT_LT(profile_.settings.sensitivity, kDefaultSensitivity) << "и чувствительность";
    // Щелчок внутри панели мимо кнопок — панель открыта; снаружи — закрыта.
    menu_.click(click_at({static_cast<double>(settings_panel().x1 + 5),
                          static_cast<double>(settings_panel().y1 + 5)}));
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::None);
}

TEST_F(MenuTest, PresetRowHasNoEditor) {
    // Предустановленный в списке — без «✎»: правится копией (D-109);
    // «★» — его страница, без «Экспорта».
    profile_.pinned = {preset_id(1)};
    profile_.selected = 0;
    menu_.set_profile_number(1);
    menu_.click(click_at(center(menu_row_edit(0, kLater))));
    EXPECT_NE(menu_.panel(), Panel::Studio);
    menu_.take_requests();
    menu_.click(click_at(center(menu_row_page(0, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Scenario);
    EXPECT_EQ(menu_.page_scenario(), preset_id(1));
    menu_.click(click_at(center(page_export())));
    EXPECT_EQ(count<ExportScenario>(menu_.take_requests()), 0);
}

// Редактор темы (D-51): открыть просит программа, правки — в меню.
class ThemeEditorMenuTest : public MenuTest {
protected:
    ThemeEditorMenuTest() {
        menu_.click(click_at(center(mini_button(MiniButton::Settings))));
        menu_.click(click_at(center(settings_theme_edit())));
        EXPECT_EQ(count<EditTheme>(menu_.take_requests()), 1);
        EXPECT_EQ(menu_.panel(), Panel::Settings) << "редактор открывает программа";
        menu_.open_theme_editor(kThemes.front().theme, "dark", "Своя 1", true);
        EXPECT_EQ(menu_.panel(), Panel::ThemeEditor);
    }
    const ThemeEditor& editor() { return menu_.theme_editor(); }
    void wheel_at(Vec2 p, float y) {
        menu_.drag(p, false);  // курсор кадра
        menu_.wheel({.y = y, .time = kLater});
    }
};

TEST_F(ThemeEditorMenuTest, ThemeRowCyclesLeftEditsRight) {
    const Rect row = settings_toggle(kSettingsThemeRow);
    EXPECT_EQ(settings_theme_cycle().x1, row.x1);
    EXPECT_EQ(settings_theme_edit().x2, row.x2);
    EXPECT_LT(settings_theme_cycle().x2, settings_theme_edit().x1);
}

TEST_F(ThemeEditorMenuTest, RowsSelectSlidersSetDragFollows) {
    menu_.click(click_at(center(theme_editor_row(2))));
    EXPECT_EQ(editor().selected(), 2);
    menu_.click(click_at(center(theme_editor_row(1))));  // акцент: не белый
    const Rect red = theme_editor_slider(0);
    menu_.click(click_at({static_cast<double>(red.x1), center(red).y}));
    EXPECT_EQ(editor().channel(0), 0);
    menu_.click(click_at({static_cast<double>(red.x2), center(red).y}));
    EXPECT_EQ(editor().channel(0), 255);
    // Зелёный: щелчок посередине, затем курсор — вправо за край, ЛКМ зажата.
    const Rect green = theme_editor_slider(1);
    menu_.click(click_at(center(green)));
    EXPECT_NEAR(editor().channel(1), 128, 1);
    menu_.drag({static_cast<double>(green.x2 + 50), 0}, true);
    EXPECT_EQ(editor().channel(1), 255) << "за краем — край";
    menu_.drag({static_cast<double>(green.x1), 0}, false);
    menu_.drag({static_cast<double>(green.x1), 0}, true);
    EXPECT_EQ(editor().channel(1), 255) << "ЛКМ отпущена — ползунок стоит";
    EXPECT_TRUE(editor().changed());
    EXPECT_EQ(menu_.panel(), Panel::ThemeEditor);
}

TEST_F(ThemeEditorMenuTest, WheelOverSliderStepsOverListScrolls) {
    menu_.click(click_at(center(theme_editor_slider(3))));
    const int alpha = editor().channel(3);
    wheel_at(center(theme_editor_label(3)), 1.0F);
    EXPECT_EQ(editor().channel(3), alpha + 1);
    wheel_at(center(theme_editor_slider(3)), -2.0F);
    EXPECT_EQ(editor().channel(3), alpha - 1);
    wheel_at(center(theme_editor_list()), -1.0F);
    EXPECT_EQ(editor().scroll(), 3) << "щелчок колёсика — три строки";
    wheel_at({5, 5}, -1.0F);
    EXPECT_EQ(editor().scroll(), 3) << "мимо списка и ползунков — ничего";
}

TEST_F(ThemeEditorMenuTest, KeysMoveSelectionEscapeDiscards) {
    menu_.key({.key = Key::Down, .time = kLater});
    menu_.key({.key = Key::PageDown, .time = kLater});
    EXPECT_EQ(editor().selected(), 1 + kEditorRows);
    menu_.key({.key = Key::Up, .time = kLater});
    EXPECT_EQ(editor().selected(), kEditorRows);
    menu_.key({.key = Key::PageUp, .time = kLater});
    EXPECT_EQ(editor().selected(), 0);
    // Прочие клавиши редактор не закрывают и выбор не двигают.
    for (const Key k : {Key::Space, Key::R, Key::M, Key::Enter})
        menu_.key({.key = k, .time = kLater});
    EXPECT_EQ(editor().selected(), 0);
    EXPECT_EQ(menu_.panel(), Panel::ThemeEditor);
    menu_.click(click_at(center(theme_editor_slider(0))));
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::ThemeEditor) << "щелчок мимо панели правки не теряет";
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    EXPECT_EQ(count<SaveTheme>(menu_.take_requests()), 0);
}

TEST_F(ThemeEditorMenuTest, TrackClickScrollsToTopAndBottom) {
    const Rect track = theme_editor_track();
    menu_.click(click_at({center(track).x, static_cast<double>(track.y2)}));
    EXPECT_EQ(editor().scroll(), kEditorMaxScroll);
    menu_.click(click_at({center(track).x, static_cast<double>(track.y1)}));
    EXPECT_EQ(editor().scroll(), 0);
    EXPECT_EQ(menu_.panel(), Panel::ThemeEditor);
}

TEST_F(ThemeEditorMenuTest, SaveAsksToWriteEditedTheme) {
    menu_.click(click_at(center(theme_editor_row(1))));
    menu_.click(click_at(
        {static_cast<double>(theme_editor_slider(0).x1), center(theme_editor_slider(0)).y}));
    menu_.click(click_at(center(theme_editor_save())));
    EXPECT_EQ(menu_.panel(), Panel::ThemeEditor) << "закроет запись, а не щелчок";
    const std::vector<MenuRequest> r = menu_.take_requests();
    ASSERT_EQ(r.size(), 1U);
    const auto* save = std::get_if<SaveTheme>(&r.front());
    ASSERT_NE(save, nullptr);
    EXPECT_EQ(save->name, "Своя 1");
    EXPECT_EQ(save->base, "dark");
    EXPECT_EQ(save->theme.accent.r, 0);
    EXPECT_EQ(save->theme.background, kThemes.front().theme.background);
    // Не записалась — правки на месте, «Сохранить» ещё раз; записалась —
    // к настройкам.
    EXPECT_EQ(editor().channel(0), 0);
    menu_.click(click_at(center(theme_editor_save())));
    EXPECT_EQ(count<SaveTheme>(menu_.take_requests()), 1);
    menu_.theme_saved();
    EXPECT_EQ(menu_.panel(), Panel::Settings);
}

TEST_F(ThemeEditorMenuTest, UnchangedPlayerThemeIsNotRewrittenCancelCloses) {
    menu_.open_theme_editor(kThemes.front().theme, "dark", "моя", false);
    menu_.click(click_at(center(theme_editor_save())));
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    EXPECT_EQ(count<SaveTheme>(menu_.take_requests()), 0) << "писать нечего";
    // Новая из встроенной без правок — копия: пишется.
    menu_.open_theme_editor(kThemes.front().theme, "dark", "Своя 1", true);
    menu_.click(click_at(center(theme_editor_save())));
    EXPECT_EQ(count<SaveTheme>(menu_.take_requests()), 1);
    menu_.theme_saved();
    menu_.open_theme_editor(kThemes.front().theme, "dark", "Своя 1", true);
    menu_.click(click_at(center(theme_editor_cancel())));
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    EXPECT_EQ(count<SaveTheme>(menu_.take_requests()), 0);
}

TEST_F(ThemeEditorMenuTest, LayoutFitsPanelWithoutOverlaps) {
    const Rect p = theme_editor_panel();
    const auto inside = [&](const Rect& r) {
        return r.x1 >= p.x1 && r.x2 <= p.x2 && r.y1 >= p.y1 && r.y2 <= p.y2;
    };
    EXPECT_TRUE(inside(theme_editor_list()));
    EXPECT_LE(theme_editor_row(kEditorRows - 1).y2, theme_editor_list().y2);
    EXPECT_LT(theme_editor_row(0).x2, theme_editor_track().x1);
    EXPECT_LT(theme_editor_list().x2, theme_editor_sample().x1);
    for (int c = 0; c < kColorChannels; ++c) {
        EXPECT_TRUE(inside(theme_editor_slider(c))) << c;
        EXPECT_LT(theme_editor_label(c).y2, theme_editor_slider(c).y1 + 1) << c;
        if (c > 0) {
            EXPECT_LT(theme_editor_slider(c - 1).y2, theme_editor_label(c).y1) << c;
        }
    }
    EXPECT_LT(theme_editor_sample().y2, theme_editor_label(0).y1);
    EXPECT_LT(theme_editor_slider(kColorChannels - 1).y2, theme_editor_reset().y1);
    EXPECT_LT(theme_editor_list().y2, theme_editor_save().y1);
    EXPECT_TRUE(inside(theme_editor_save()));
    EXPECT_TRUE(inside(theme_editor_cancel()));
    EXPECT_LT(theme_editor_save().x2, theme_editor_cancel().x1);
}

TEST_F(MenuTest, DataFolderRowsAndExportAreRequests) {
    menu_.click(click_at(center(mini_button(MiniButton::Settings))));
    menu_.click(click_at(center(settings_toggle(kSettingsOpenFolderRow))));
    menu_.click(click_at(center(settings_toggle(kSettingsChooseFolderRow))));
    std::vector<MenuRequest> r = menu_.take_requests();
    EXPECT_EQ(count<OpenDataFolder>(r), 1);
    EXPECT_EQ(count<ChooseDataFolder>(r), 1);
    EXPECT_EQ(menu_.panel(), Panel::Settings);
    // Строки папки — выше сброса и внутри панели.
    EXPECT_LT(settings_toggle(kSettingsChooseFolderRow).y2, settings_reset().y1);
    EXPECT_LT(settings_reset().y2, settings_panel().y2 - 28) << "под сбросом — подпись";
    for (int row = 0; row < kSettingsResetRow; ++row)
        EXPECT_LE(settings_row_y(row) + kSettingsButton, settings_row_y(row + 1)) << row;
    menu_.key({.key = Key::Escape, .time = kLater});

    menu_.click(click_at(center(mini_button(MiniButton::History))));
    menu_.take_requests();
    menu_.click(click_at(center(history_export())));
    r = menu_.take_requests();
    EXPECT_EQ(count<ExportHistory>(r), 1);
    EXPECT_EQ(menu_.panel(), Panel::History);
}

TEST_F(MenuTest, ProfilesSwitchOnlyToAnother) {
    menu_.click(click_at(center(mini_button(MiniButton::Profile))));
    ASSERT_EQ(menu_.panel(), Panel::Profiles);
    menu_.click(click_at(center(profile_row(1))));
    EXPECT_TRUE(menu_.take_requests().empty()) << "профиль 1 уже открыт";
    menu_.click(click_at(center(profile_row(3))));
    const std::vector<MenuRequest> r = menu_.take_requests();
    ASSERT_EQ(r.size(), 1U);
    ASSERT_TRUE(std::holds_alternative<SwitchProfile>(r[0]));
    EXPECT_EQ(std::get<SwitchProfile>(r[0]).number, 3);
    EXPECT_EQ(menu_.panel(), Panel::Profiles) << "панель остаётся";
    // Программа открыла профиль 3 — выбранный сценарий из него, не прежний.
    menu_.hover(center(menu_row(1, kLater)), kLater);
    profile_.selected = 4;
    menu_.set_profile_number(3);
    EXPECT_EQ(menu_.selected(), 4);
    menu_.key({.key = Key::Escape, .time = kLater});
    EXPECT_EQ(menu_.panel(), Panel::None);
    // Щелчок по панели мимо строк её не закрывает, вне панели — закрывает.
    menu_.click(click_at(center(mini_button(MiniButton::Profile))));
    const Rect panel = profiles_panel();
    menu_.click(click_at({static_cast<double>(panel.x1 + 2), static_cast<double>(panel.y1 + 2)}));
    EXPECT_EQ(menu_.panel(), Panel::Profiles);
    EXPECT_TRUE(menu_.take_requests().empty());
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::None);
}

// Место вида нейросети наименьшего размера (окно «Нейросеть», D-110).
constexpr Rect kAiArea{100, 50, 100 + kAiMinW, 50 + kAiMinH};

TEST(Layout, AiViewFitsItsArea) {
    // Нейросеть (D-98): в месте наименьшего размера кнопки вида и ряды
    // настроек — в нём и не налезают друг на друга.
    const Rect a = kAiArea;
    const auto overlap = [](const Rect& x, const Rect& y) {
        return x.x1 <= y.x2 && y.x1 <= x.x2 && x.y1 <= y.y2 && y.y1 <= x.y2;
    };
    for (const Rect& r : {ai_request_box(a), ai_send(a), ai_settings_open(a), ai_reply_area(a),
                          ai_apply(a), ai_discard(a), ai_revert(a), ai_settings_close(a)}) {
        EXPECT_GE(r.x1, a.x1);
        EXPECT_LE(r.x2, a.x2);
        EXPECT_GE(r.y1, a.y1);
        EXPECT_LE(r.y2, a.y2);
    }
    EXPECT_FALSE(overlap(ai_send(a), ai_settings_open(a)));
    EXPECT_FALSE(overlap(ai_apply(a), ai_discard(a)));
    EXPECT_FALSE(overlap(ai_discard(a), ai_revert(a)));
    EXPECT_FALSE(overlap(ai_request_box(a), ai_send(a)));
    EXPECT_FALSE(overlap(ai_reply_area(a), ai_apply(a)));
    for (int i = 0; i < kAiSettingRows; ++i) {
        const Rect row = ai_setting_row(static_cast<AiSettingRow>(i), a);
        EXPECT_FALSE(overlap(row, ai_settings_close(a))) << i;
        EXPECT_LT(row.y2, ai_apply(a).y1) << i;
    }
}

TEST(Layout, AiVideoViewFitsItsArea) {
    // «По видео…» (D-99): кнопка — в ряду «Отправить» между ней и
    // настройками; вид записи — над кнопками внизу, части не налезают.
    const Rect a = kAiArea;
    const auto overlap = [](const Rect& x, const Rect& y) {
        return x.x1 <= y.x2 && y.x1 <= x.x2 && x.y1 <= y.y2 && y.y1 <= x.y2;
    };
    EXPECT_FALSE(overlap(ai_video_open(a), ai_send(a)));
    EXPECT_FALSE(overlap(ai_video_open(a), ai_settings_open(a)));
    EXPECT_FALSE(overlap(ai_ffmpeg_check(a), ai_setting_row(AiSettingRow::FfmpegState, a)));
    const std::vector<Rect> parts{
        ai_video_file(a),        ai_video_pick(a),       ai_video_thumb(a),
        ai_video_start_minus(a), ai_video_start_plus(a), ai_video_length_minus(a),
        ai_video_length_plus(a), ai_video_frames(a),     ai_video_game(a),
        ai_video_timeline(a),    ai_video_state(a),      ai_video_note(a)};
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const Rect& r = parts[i];
        EXPECT_GE(r.x1, a.x1) << i;
        EXPECT_LE(r.x2, a.x2) << i;
        EXPECT_GE(r.y1, a.y1) << i;
        EXPECT_LT(r.y2, ai_apply(a).y1) << i;
        for (std::size_t j = i + 1; j < parts.size(); ++j)
            EXPECT_FALSE(overlap(r, parts[j])) << i << " " << j;
    }
    // Начало и длина — справа от кадра шкалы, их «−»/«+» — в своих рядах.
    EXPECT_GT(ai_video_start(a).x1, ai_video_thumb(a).x2);
    EXPECT_TRUE(ai_video_start(a).contains(center(ai_video_start_minus(a))));
    EXPECT_TRUE(ai_video_length(a).contains(center(ai_video_length_plus(a))));
    // Кадр шкалы — 16:9.
    const Rect thumb = ai_video_thumb(a);
    EXPECT_NEAR(static_cast<double>(thumb.x2 - thumb.x1) / (thumb.y2 - thumb.y1), 16.0 / 9.0, 0.02);
}

TEST(Layout, MiniButtonsAreTheDrawnRectangles) {
    // (10, H−35)–(100, H−10), шаг 100.
    const Rect help = mini_button(MiniButton::Help);
    EXPECT_EQ(help.x1, 10);
    EXPECT_EQ(help.x2, 100);
    EXPECT_EQ(help.y1, kH - 35);
    EXPECT_EQ(help.y2, kH - 10);
    EXPECT_EQ(mini_button(MiniButton::Profile).x1, 410) << "«Рекордов» нет (D-90)";
    EXPECT_FALSE(help.contains({103, 570})) << "у образца попадание шло до 105";
}

// ---- «Здоровье» (D-88, D-96) ----

// Запрос начала замера здоровья среди requests; нет — пусто.
std::optional<StartHealth> start_request(const std::vector<MenuRequest>& requests) {
    for (const MenuRequest& r : requests)
        if (const auto* h = std::get_if<StartHealth>(&r)) return *h;
    return std::nullopt;
}

TEST_F(MenuTest, HealthButtonOpensThePanelAndStartAsksTheSurveyFirst) {
    EXPECT_EQ(menu_.click(click_at(center(mini_button(MiniButton::Health)))), std::nullopt);
    EXPECT_EQ(menu_.panel(), Panel::Health);
    EXPECT_EQ(menu_.health_protocol(), HealthProtocol::Short);
    menu_.click(click_at(center(health_tab(1))));
    EXPECT_EQ(menu_.health_protocol(), HealthProtocol::Long);
    // Опрос включён по умолчанию (D-96): сперва он, ответы — с чистого листа.
    menu_.click(click_at(center(health_start())));
    EXPECT_EQ(menu_.panel(), Panel::HealthSurvey);
    EXPECT_FALSE(menu_.survey().sleep_hours);
    EXPECT_TRUE(menu_.take_requests().empty());
    // Сон: первый шаг — 7 ч, затем полчаса; сонливость — 3, затем по 1.
    menu_.click(click_at(center(survey_plus(0))));
    menu_.click(click_at(center(survey_plus(0))));
    menu_.click(click_at(center(survey_minus(1))));
    menu_.click(click_at(center(survey_minus(1))));
    menu_.click(click_at(center(survey_row(4))));
    EXPECT_EQ(menu_.survey().sleep_hours, 7.5);
    EXPECT_EQ(menu_.survey().sleepiness, 2);
    EXPECT_TRUE(menu_.survey().unwell);
    menu_.click(click_at(center(survey_button(0))));
    const std::optional<StartHealth> start = start_request(menu_.take_requests());
    ASSERT_TRUE(start.has_value());
    EXPECT_EQ(start.value_or(StartHealth{}).protocol, HealthProtocol::Long);
    EXPECT_EQ(start.value_or(StartHealth{}).survey, menu_.survey());
    EXPECT_EQ(menu_.panel(), Panel::Health) << "после замера — снова «Здоровье»";
    // «Пропустить» — без ответов; Esc в опросе — назад к «Здоровью».
    menu_.click(click_at(center(health_start())));
    menu_.key({.key = Key::Escape});
    EXPECT_EQ(menu_.panel(), Panel::Health);
    menu_.click(click_at(center(health_start())));
    menu_.click(click_at(center(survey_button(1))));
    const std::optional<StartHealth> skipped = start_request(menu_.take_requests());
    ASSERT_TRUE(skipped.has_value());
    EXPECT_FALSE(skipped.value_or(StartHealth{.survey = HealthSurvey{}}).survey);
}

TEST_F(MenuTest, HealthSurveyOffStartsAtOnceAndIsSaved) {
    menu_.open_health();
    menu_.click(click_at(center(health_survey_toggle())));
    EXPECT_FALSE(profile_.settings.health_survey);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1);
    menu_.click(click_at(center(health_start())));
    const std::optional<StartHealth> start = start_request(menu_.take_requests());
    ASSERT_TRUE(start.has_value());
    EXPECT_FALSE(start.value_or(StartHealth{.survey = HealthSurvey{}}).survey);
    EXPECT_EQ(menu_.panel(), Panel::Health);
}

TEST_F(MenuTest, NewSeriesIsAskedFirstAndBirthYearSteps) {
    menu_.open_health();
    menu_.click(click_at(center(health_new_series())));
    EXPECT_TRUE(menu_.series_asked());
    menu_.key({.key = Key::Escape});
    EXPECT_FALSE(menu_.series_asked());
    EXPECT_EQ(profile_.settings.health_series, 1) << "Esc — прежняя серия";
    menu_.click(click_at(center(health_new_series())));
    menu_.key({.key = Key::Enter});
    EXPECT_EQ(profile_.settings.health_series, 2);
    EXPECT_EQ(count<SaveProfile>(menu_.take_requests()), 1);
    // Год рождения: не указан — первый шаг ставит 1990; не позже, чем за
    // пять лет до сегодня; «×» — снова не указан.
    menu_.set_today({.year = 2026, .month = 10, .day = 22});
    menu_.click(click_at(center(health_birth(2))));
    EXPECT_EQ(profile_.settings.birth_year, 1990);
    menu_.click(click_at(center(health_birth(0))));
    EXPECT_EQ(profile_.settings.birth_year, 1980);
    for (int i = 0; i < 6; ++i)
        menu_.click(click_at(center(health_birth(3))));
    EXPECT_EQ(profile_.settings.birth_year, 2021);
    menu_.click(click_at(center(health_birth(kBirthButtons - 1))));
    EXPECT_EQ(profile_.settings.birth_year, 0);
    // Мимо панели — в меню.
    menu_.click(click_at({5, 5}));
    EXPECT_EQ(menu_.panel(), Panel::None);
}

TEST_F(MenuTest, HealthReportIsOfTheSeriesAndProtocolAndHintsNewHardware) {
    HealthSession a;
    a.when = {.year = 2026, .month = 10, .day = 20, .hour = 20};
    a.hardware = "ПК 1";
    HealthSession b = a;
    b.protocol = HealthProtocol::Long;
    HealthSession c = a;
    c.series = 2;
    profile_.health = {a, b, a, c};
    menu_.open_health();
    EXPECT_EQ(menu_.health_sessions().size(), 2U);
    EXPECT_EQ(menu_.health_report().sessions.size(), 2U);
    menu_.click(click_at(center(health_tab(1))));
    EXPECT_EQ(menu_.health_sessions().size(), 1U);
    // Новая сессия — оценка заново; другие данные того же числа — тоже.
    profile_.health.push_back(b);
    EXPECT_EQ(menu_.health_report().sessions.size(), 2U);
    profile_.health.back() = a;
    profile_.health.back().when.minute = 2;
    EXPECT_EQ(menu_.health_report().sessions.size(), 1U);
    profile_.health.back().protocol = HealthProtocol::Long;
    profile_.health.back().when.minute = 1;
    EXPECT_EQ(menu_.health_report().sessions.size(), 2U);
    EXPECT_FALSE(menu_.health_key_changed()) << "ключа ещё нет";
    menu_.set_health_key("ПК 1");
    EXPECT_FALSE(menu_.health_key_changed());
    menu_.set_health_key("ПК 2");
    EXPECT_TRUE(menu_.health_key_changed());
}

// ---- Нейросеть в редакторе (D-98) ----

// Нейросеть (D-98) — окно «Нейросеть» «Конструктора» (D-110): прочие окна
// свёрнуты, оно — во всё окно; набор — в поле запроса.
class MenuAiTest : public MenuTest {
protected:
    MenuAiTest() {
        menu_.set_field({.w = 1000, .h = 700});
        menu_.click(click_at(center(menu_row_edit(1, kLater))));
        for (int i = 0; i < kDockWindows; ++i) {
            const auto w = static_cast<DockWindow>(i);
            if (w == DockWindow::Ai) continue;
            const StudioView v = menu_.studio().view();
            const auto pane = std::ranges::find(v.dock.panes, w, &DockPane::window);
            if (pane != v.dock.panes.end()) menu_.click(click_at(center(pane->collapse)));
        }
        area_ = menu_.studio().ai_area().value_or(Rect{});
        menu_.ai().set_key_state({.has_key = true, .tail = "1234", .persistent = true, .why = {}});
        menu_.click(click_at(center(ai_request_box(area_))));
        menu_.take_requests();
    }

    /// Сценарий вкладки — черновиком нейросети.
    [[nodiscard]] ScenarioDraft draft() const {
        const StudioState s = menu_.studio().studio().state();
        return {.name = s.name, .stages = s.stages, .description = s.about.description};
    }

    void type(std::string_view text) { menu_.text({.text = std::string(text), .time = kLater}); }
    void press(Key key) { menu_.key({.key = key, .time = kLater}); }

    template <class T>
    std::optional<T> first(const std::vector<MenuRequest>& requests) {
        for (const MenuRequest& r : requests)
            if (const T* t = std::get_if<T>(&r)) return *t;
        return std::nullopt;
    }
    /// Запрос T — есть; нет — провал и пустой.
    template <class T>
    T only(const std::vector<MenuRequest>& requests) {
        const std::optional<T> t = first<T>(requests);
        if (!t) ADD_FAILURE() << "нет запроса";
        return t.value_or(T{});
    }

    Rect area_;
};

TEST_F(MenuAiTest, TypingGoesToRequestWhileItHasFocus) {
    ASSERT_TRUE(menu_.ai_shown());
    ASSERT_TRUE(menu_.wants_text());
    EXPECT_EQ(menu_.studio().focus(), DockWindow::Ai);
    const std::string name = draft().name;
    type("Сделай сложнее");
    EXPECT_EQ(menu_.ai().request(), "Сделай сложнее");
    EXPECT_EQ(draft().name, name);
    press(Key::Backspace);
    EXPECT_EQ(menu_.ai().request(), "Сделай сложне");
    // Щелчок мимо окна — набор не в поле запроса.
    menu_.click(click_at({5, 5}));
    EXPECT_FALSE(menu_.wants_text());
    type("!");
    EXPECT_EQ(menu_.ai().request(), "Сделай сложне");
}

TEST_F(MenuAiTest, SendCarriesDraftAndRequest) {
    type("Добавь этап на цвет");
    press(Key::Enter);
    const std::vector<MenuRequest> requests = menu_.take_requests();
    const auto send = only<AiSend>(requests);
    EXPECT_EQ(send.request, "Добавь этап на цвет");
    EXPECT_EQ(send.draft, draft());
    EXPECT_EQ(send.settings.provider, Provider::Anthropic);
    EXPECT_EQ(send.requests_per_day, kDefaultAiRequestsPerDay);
    EXPECT_EQ(count<SaveProfile>(requests), 0) << "Enter в поле запроса — не «Сохранить»";
    EXPECT_EQ(menu_.ai().state(), AiState::Waiting);
    // Пока ждём — второй раз не уходит; «Прервать» — тот же кнопкой.
    press(Key::Enter);
    EXPECT_FALSE(first<AiSend>(menu_.take_requests()).has_value());
    menu_.click(click_at(center(ai_send(area_))));
    EXPECT_TRUE(first<AiCancel>(menu_.take_requests()).has_value());
    EXPECT_EQ(menu_.ai().state(), AiState::Idle);
    EXPECT_EQ(menu_.ai().notice(), "Запрос прерван");
}

TEST_F(MenuAiTest, BlockedWithoutKeyOrText) {
    press(Key::Enter);
    EXPECT_FALSE(first<AiSend>(menu_.take_requests()).has_value());
    EXPECT_EQ(menu_.ai().notice(), "Напишите, что сделать со сценарием");
    menu_.ai().set_key_state({});
    type("Сделай");
    press(Key::Enter);
    EXPECT_FALSE(first<AiSend>(menu_.take_requests()).has_value());
    EXPECT_EQ(menu_.ai().notice(), "Нужен ключ API — «Настройки нейросети»");
    // Запросы на сегодня кончились.
    menu_.ai().set_key_state({.has_key = true, .tail = {}, .persistent = true, .why = {}});
    AiSettings s;
    s.usage.requests = s.requests_per_day;
    menu_.ai().set_settings(s);
    press(Key::Enter);
    EXPECT_EQ(menu_.ai().notice(), "Запросы к нейросети на сегодня кончились");
}

TEST_F(MenuTest, StudioAiWindowEditsTheTab) {
    menu_.set_field({.w = 1000, .h = 700});
    menu_.click(click_at(center(menu_row_edit(2, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    // Мало места — вида нет: просьба растянуть окно.
    EXPECT_FALSE(menu_.studio().ai_area());
    EXPECT_FALSE(menu_.ai_shown());
    // Все окна, кроме «Нейросети», свёрнуты — она во всё окно.
    for (int i = 0; i < kDockWindows; ++i) {
        const auto w = static_cast<DockWindow>(i);
        if (w == DockWindow::Ai) continue;
        const StudioView v = menu_.studio().view();
        const auto pane = std::ranges::find(v.dock.panes, w, &DockPane::window);
        ASSERT_NE(pane, v.dock.panes.end());
        menu_.click(click_at(center(pane->collapse)));
    }
    const std::optional<Rect> area = menu_.studio().ai_area();
    ASSERT_TRUE(area);
    EXPECT_TRUE(menu_.ai_shown());
    menu_.ai().set_key_state({.has_key = true, .tail = "1234", .persistent = true, .why = {}});
    // Поле запроса — набор в него, Enter — отправить.
    menu_.click(click_at(center(ai_request_box(*area))));
    EXPECT_EQ(menu_.studio().focus(), DockWindow::Ai);
    ASSERT_TRUE(menu_.wants_text());
    menu_.text({.text = "Добавь этап", .time = kLater});
    EXPECT_EQ(menu_.ai().request(), "Добавь этап");
    menu_.key({.key = Key::Enter, .time = kLater});
    menu_.take_requests();
    const Scenario before = *menu_.studio().studio().scenario();
    ScenarioDraft after{
        .name = "Разминка", .stages = before.stages, .description = "Разминка и цвет"};
    after.stages.push_back(stage_of(preset_options(0, PresetSettings{})));
    menu_.ai().finished({.ok = true,
                         .reply = "Добавил этап",
                         .plan = {"Новый этап 2: цвет окна"},
                         .notes = {},
                         .error = {},
                         .result = after,
                         .changed = true});
    ASSERT_TRUE(menu_.ai().can_apply());
    menu_.click(click_at(center(ai_apply(*area))));
    const Scenario& s = *menu_.studio().studio().scenario();
    EXPECT_EQ(s.name, "Разминка");
    EXPECT_EQ(s.stages.size(), 2U);
    EXPECT_EQ(s.about.description, "Разминка и цвет");
    // Правка нейросети — правка вкладки: Ctrl+Z её снимает.
    menu_.key({.key = Key::Shortcut, .time = kLater, .letter = 'z', .shift = false, .ctrl = true});
    EXPECT_EQ(menu_.studio().studio().scenario()->name, before.name);
    EXPECT_EQ(menu_.studio().studio().scenario()->stages.size(), 1U);
    // Другая вкладка — разговор заново: прежние версии забыты.
    EXPECT_EQ(menu_.ai().versions(), 1U);
    menu_.studio().studio().open(profile_.scenarios[1].id);
    menu_.drag({.x = 1, .y = 1}, false);
    EXPECT_EQ(menu_.ai().versions(), 0U);
    EXPECT_EQ(menu_.ai().state(), AiState::Idle);
}

TEST_F(MenuAiTest, ApplyDiscardAndRevert) {
    const ScenarioDraft before = draft();
    type("Добавь этап");
    press(Key::Enter);
    menu_.take_requests();
    ScenarioDraft after = before;
    after.name = "Разминка";
    after.description = "Разминка и цвет";
    after.stages.push_back(stage_of(preset_options(0, PresetSettings{})));
    menu_.ai().finished({.ok = true,
                         .reply = "Добавил этап",
                         .plan = {"Имя: Разминка", "Новый этап 2: цвет окна"},
                         .notes = {},
                         .error = {},
                         .result = after,
                         .changed = true});
    ASSERT_TRUE(menu_.ai().can_apply());
    menu_.click(click_at(center(ai_apply(area_))));
    EXPECT_EQ(draft(), after) << "правка — сценарием вкладки (D-110)";
    EXPECT_EQ(menu_.studio().studio().scenario()->name, "Разминка");
    EXPECT_EQ(menu_.studio().studio().scenario()->about.description, "Разминка и цвет")
        << "set_description (D-102)";
    EXPECT_EQ(menu_.studio().studio().scenario()->stages.size(), 2U);
    EXPECT_EQ(menu_.ai().versions(), 1U);
    EXPECT_EQ(menu_.ai().state(), AiState::Idle);
    // «Вернуть прежний» — сценарий до правки нейросети.
    menu_.click(click_at(center(ai_revert(area_))));
    EXPECT_EQ(draft(), before);
    EXPECT_EQ(menu_.ai().versions(), 0U);
    // Ответ с ошибкой — «Отбросить» убирает его, сценарий как был.
    press(Key::Enter);
    menu_.ai().finished({.ok = false,
                         .reply = {},
                         .plan = {},
                         .notes = {},
                         .error = "Ошибка поставщика (HTTP 401): invalid x-api-key",
                         .result = {},
                         .changed = false});
    EXPECT_EQ(menu_.ai().state(), AiState::Failed);
    EXPECT_FALSE(menu_.ai().can_apply());
    menu_.click(click_at(center(ai_discard(area_))));
    EXPECT_EQ(menu_.ai().state(), AiState::Idle);
    EXPECT_EQ(draft(), before);
}

TEST_F(MenuAiTest, ClosingStudioCancelsWaiting) {
    type("Сделай");
    press(Key::Enter);
    menu_.take_requests();
    press(Key::Escape);
    EXPECT_EQ(menu_.panel(), Panel::None);
    EXPECT_TRUE(first<AiCancel>(menu_.take_requests()).has_value());
}

TEST_F(MenuAiTest, Settings) {
    menu_.click(click_at(center(ai_settings_open(area_))));
    ASSERT_TRUE(menu_.ai().settings_open());
    // Поставщик по кругу — настройки записываются.
    menu_.click(click_at(center(ai_setting_row(AiSettingRow::Provider, area_))));
    EXPECT_EQ(menu_.ai().settings().provider, Provider::OpenAI);
    EXPECT_EQ(only<SaveAi>(menu_.take_requests()).settings.provider, Provider::OpenAI);
    // Модель: набор — только видимые знаки ASCII; записывается, когда поле
    // отпущено.
    menu_.click(click_at(center(ai_setting_row(AiSettingRow::Model, area_))));
    type("gpt-6 luna\n");
    EXPECT_EQ(menu_.ai().settings().models.at(static_cast<std::size_t>(Provider::OpenAI)),
              "gpt-6luna");
    EXPECT_FALSE(first<SaveAi>(menu_.take_requests()).has_value());
    press(Key::Enter);
    EXPECT_EQ(only<SaveAi>(menu_.take_requests())
                  .settings.models.at(static_cast<std::size_t>(Provider::OpenAI)),
              "gpt-6luna");
    // Ключ: набор — в хранилище по Enter, на экране — не виден.
    menu_.click(click_at(center(ai_setting_row(AiSettingRow::Key, area_))));
    type(" not-a-real-key\r\n");
    EXPECT_EQ(menu_.ai().key_input(), "not-a-real-key");
    press(Key::Enter);
    auto key = only<AiSaveKey>(menu_.take_requests());
    EXPECT_EQ(key.provider, Provider::OpenAI);
    EXPECT_EQ(key.key, "not-a-real-key");
    EXPECT_TRUE(menu_.ai().key_input().empty());
    // «Удалить» — пустой ключ.
    menu_.click(click_at(center(ai_key_clear(area_))));
    key = only<AiSaveKey>(menu_.take_requests());
    EXPECT_TRUE(key.key.empty());
    // «Запросов в день»: «−»/«+» шагом, в границах.
    menu_.click(click_at(center(ai_limit_plus(area_))));
    EXPECT_EQ(menu_.ai().settings().requests_per_day, kDefaultAiRequestsPerDay + kAiRequestsStep);
    for (int i = 0; i < 20; ++i)
        menu_.click(click_at(center(ai_limit_minus(area_))));
    EXPECT_EQ(menu_.ai().settings().requests_per_day, kMinAiRequestsPerDay);
    // Проверка подключения — одно обращение.
    menu_.click(click_at(center(ai_check(area_))));
    EXPECT_EQ(only<AiCheck>(menu_.take_requests()).settings.model, "gpt-6luna");
    EXPECT_TRUE(menu_.ai().checking());
    menu_.ai().checked(true, "Подключение есть");
    EXPECT_FALSE(menu_.ai().checking());
    EXPECT_EQ(menu_.ai().check_text(), "Подключение есть");
    // Обратно к запросу: набор — снова в него.
    menu_.click(click_at(center(ai_settings_close(area_))));
    EXPECT_FALSE(menu_.ai().settings_open());
    type("x");
    EXPECT_EQ(menu_.ai().request(), "x");
}

TEST_F(MenuAiTest, CustomNeedsUrlAndModel) {
    AiSettings s;
    s.provider = Provider::Custom;
    menu_.ai().set_settings(s);
    menu_.ai().set_key_state({});
    type("Сделай");
    press(Key::Enter);
    EXPECT_EQ(menu_.ai().notice(),
              "Впишите адрес своего поставщика: https://… или http://localhost…");
    s.url = "http://localhost:11434/v1";
    menu_.ai().set_settings(s);
    press(Key::Enter);
    EXPECT_EQ(menu_.ai().notice(), "Впишите модель своего поставщика");
    s.models.at(static_cast<std::size_t>(Provider::Custom)) = "qwen3";
    menu_.ai().set_settings(s);
    press(Key::Enter);
    // Без ключа — можно: свой адрес часто без него.
    EXPECT_TRUE(first<AiSend>(menu_.take_requests()).has_value());
}

// ---- «По видео…» (D-99) ----

TEST_F(MenuAiTest, VideoViewChecksFfmpegAndPicksFile) {
    menu_.click(click_at(center(ai_video_open(area_))));
    ASSERT_TRUE(menu_.ai().video_open());
    // Без ffmpeg — подсказка сразу: проверка — при первом открытии.
    const std::vector<MenuRequest> requests = menu_.take_requests();
    EXPECT_EQ(only<FfmpegCheck>(requests).ffmpeg, "ffmpeg");
    EXPECT_TRUE(menu_.ai().ffmpeg_checking());
    menu_.ai().ffmpeg_checked(false, "Нет ffmpeg");
    EXPECT_EQ(menu_.ai().ffmpeg_text(), "Нет ffmpeg");
    // Набор — не в запрос: в виде записи поле не выбрано.
    type("x");
    EXPECT_EQ(menu_.ai().request(), "");
    menu_.click(click_at(center(ai_video_pick(area_))));
    EXPECT_EQ(only<VideoPick>(menu_.take_requests()).start, "");
    // Диалог ответил — запись читается.
    menu_.ai().video_chosen("C:\\Записи\\peek.mp4");
    EXPECT_TRUE(menu_.ai().video().reading);
    const auto probe = only<VideoProbe>(menu_.take_requests());
    EXPECT_EQ(probe.path, "C:\\Записи\\peek.mp4");
    EXPECT_EQ(probe.ffmpeg, "ffmpeg");
    // Следующий выбор — с папки прежнего файла.
    menu_.click(click_at(center(ai_video_file(area_))));
    EXPECT_EQ(only<VideoPick>(menu_.take_requests()).start, "C:\\Записи\\");
    // Вид закрыт и открыт снова — ffmpeg тот же, не проверяется заново.
    menu_.click(click_at(center(ai_settings_close(area_))));
    EXPECT_FALSE(menu_.ai().video_open());
    menu_.click(click_at(center(ai_video_open(area_))));
    EXPECT_FALSE(first<FfmpegCheck>(menu_.take_requests()).has_value());
}

TEST_F(MenuAiTest, ClipFollowsStepsTimelineAndRecording) {
    menu_.click(click_at(center(ai_video_open(area_))));
    menu_.ai().video_chosen("/home/p/peek.mkv");
    menu_.take_requests();
    // Пока длина не известна — «−»/«+» и «Приложить» не действуют.
    menu_.click(click_at(center(ai_video_start_plus(area_))));
    menu_.click(click_at(center(ai_apply(area_))));
    EXPECT_TRUE(menu_.take_requests().empty());
    EXPECT_FALSE(menu_.ai().video().attached);
    // Прочитана: отрезок — в её границах, кадр шкалы — по началу.
    menu_.ai().video_read(3.0, {});
    EXPECT_EQ(menu_.ai().video().clip, (Clip{.start_s = 0.0, .length_s = 3.0}));
    EXPECT_EQ(only<VideoThumb>(menu_.take_requests()).at_s, 0.0);
    menu_.ai().video_read(0.0, "битый файл");
    EXPECT_EQ(menu_.ai().video().problem, "битый файл");
    menu_.ai().video_chosen("/home/p/peek.mkv");
    menu_.ai().video_read(60.0, {});
    menu_.take_requests();
    menu_.click(click_at(center(ai_video_start_plus(area_))));
    EXPECT_EQ(only<VideoThumb>(menu_.take_requests()).at_s, kClipStepS);
    menu_.click(click_at(center(ai_video_length_plus(area_))));
    EXPECT_EQ(menu_.ai().video().clip.length_s, 4.0);
    for (int i = 0; i < 20; ++i)
        menu_.click(click_at(center(ai_video_length_plus(area_))));
    EXPECT_EQ(menu_.ai().video().clip.length_s, kMaxClipS);
    // Щелчок по шкале у самого конца — отрезок упирается в конец записи.
    const Rect bar = ai_video_timeline(area_);
    menu_.click(click_at({.x = bar.x2 - 1.0, .y = (bar.y1 + bar.y2) / 2.0}));
    EXPECT_EQ(menu_.ai().video().clip.start_s, 60.0 - kMaxClipS);
    const std::uint64_t id = menu_.ai().video().thumb_id;
    menu_.ai().video_thumb("BM…", {});
    EXPECT_EQ(menu_.ai().video().thumb, "BM…");
    EXPECT_GT(menu_.ai().video().thumb_id, id);
    // Кадра нет — прежний остаётся, причина — игроку.
    menu_.ai().video_thumb({}, "Кадр не получен: нет потока");
    EXPECT_EQ(menu_.ai().video().thumb, "BM…");
    EXPECT_EQ(menu_.ai().video().problem, "Кадр не получен: нет потока");
}

TEST_F(MenuAiTest, AttachedVideoGoesWithSend) {
    menu_.click(click_at(center(ai_video_open(area_))));
    menu_.ai().video_chosen("/home/p/peek.mkv");
    menu_.ai().video_read(60.0, {});
    menu_.click(click_at(center(ai_video_game(area_))));
    type("CS2\n");
    press(Key::Backspace);
    type("2");
    EXPECT_EQ(menu_.ai().video().game, "CS2");
    menu_.click(click_at(center(ai_apply(area_))));
    EXPECT_TRUE(menu_.ai().video().attached);
    EXPECT_FALSE(menu_.ai().video_open());
    EXPECT_EQ(menu_.ai().field(), AiField::Request);
    menu_.take_requests();
    // С записью можно и без слов.
    press(Key::Enter);
    const auto send = only<AiSend>(menu_.take_requests());
    ASSERT_TRUE(send.video.has_value());
    EXPECT_EQ(send.video.value_or(AiVideoSend{}).path, "/home/p/peek.mkv");
    EXPECT_EQ(send.video.value_or(AiVideoSend{}).game, "CS2");
    EXPECT_EQ(send.video.value_or(AiVideoSend{}).clip, (Clip{.start_s = 0.0, .length_s = 5.0}));
    EXPECT_TRUE(menu_.ai().sent_video());
    // «Убрать» — запрос снова без записи.
    menu_.click(click_at(center(ai_send(area_))));
    menu_.click(click_at(center(ai_video_open(area_))));
    menu_.click(click_at(center(ai_discard(area_))));
    EXPECT_FALSE(menu_.ai().video().attached);
    menu_.click(click_at(center(ai_settings_close(area_))));
    menu_.take_requests();
    type("Сделай");
    press(Key::Enter);
    EXPECT_FALSE(only<AiSend>(menu_.take_requests()).video.has_value());
}

TEST_F(MenuAiTest, FfmpegPathInSettings) {
    menu_.click(click_at(center(ai_settings_open(area_))));
    menu_.click(click_at(center(ai_setting_row(AiSettingRow::Ffmpeg, area_))));
    EXPECT_EQ(menu_.ai().field(), AiField::Ffmpeg);
    type("  /opt/ffmpeg 7/bin/ffmpeg\t ");
    // Поле отпущено — путь без пробелов по краям записан.
    menu_.click(click_at(center(ai_ffmpeg_check(area_))));
    const std::vector<MenuRequest> requests = menu_.take_requests();
    EXPECT_EQ(only<SaveAi>(requests).settings.ffmpeg, "/opt/ffmpeg 7/bin/ffmpeg");
    EXPECT_EQ(only<FfmpegCheck>(requests).ffmpeg, "/opt/ffmpeg 7/bin/ffmpeg");
    // Пока проверка идёт — вторая не уходит.
    menu_.click(click_at(center(ai_ffmpeg_check(area_))));
    EXPECT_FALSE(first<FfmpegCheck>(menu_.take_requests()).has_value());
    menu_.ai().ffmpeg_checked(true, "ffmpeg 7.1");
    EXPECT_TRUE(menu_.ai().ffmpeg_ok());
    // Запись читает ffmpeg из настроек.
    menu_.click(click_at(center(ai_settings_close(area_))));
    menu_.click(click_at(center(ai_video_open(area_))));
    EXPECT_FALSE(first<FfmpegCheck>(menu_.take_requests()).has_value()) << "этот путь проверен";
    menu_.ai().video_chosen("/v.mp4");
    EXPECT_EQ(only<VideoProbe>(menu_.take_requests()).ffmpeg, "/opt/ffmpeg 7/bin/ffmpeg");
}

TEST_F(MenuAiTest, ReopenedStudioForgetsConversation) {
    type("Сделай");
    press(Key::Enter);
    menu_.ai().finished({.ok = true,
                         .reply = "Готово",
                         .plan = {"Имя: X"},
                         .notes = {},
                         .error = {},
                         .result = {.name = "X", .stages = {Stage{}}, .description = {}},
                         .changed = true});
    press(Key::Escape);
    menu_.click(click_at(center(menu_row_edit(1, kLater))));
    ASSERT_EQ(menu_.panel(), Panel::Studio);
    EXPECT_EQ(menu_.ai().state(), AiState::Idle);
    EXPECT_FALSE(menu_.ai().can_apply());
    EXPECT_EQ(menu_.ai().request(), "Сделай") << "набранный запрос — как был";
}

}  // namespace
}  // namespace aim::core
