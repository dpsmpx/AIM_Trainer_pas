// «Конструктор» без окна (D-110): вкладки своих сценариев, правка сразу в
// профиле с запросом записи, отмена и повтор по вкладке, код вкладки
// (D-111) — с ошибкой не применяется, версия (D-102) — раз за открытие,
// наборы, которых сценарий больше не играет, — при settle (D-95).

#include "core/studio.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "core/scenario_code.h"

namespace aim::core {
namespace {

Scenario own(std::string name, int version = 1) {
    Scenario s;
    s.name = std::move(name);
    s.about.version = version;
    return s;
}

// Профиль со своими «Флики» (№1), «Трекинг» (№2) и «Реакция» (№3).
Profile three_own() {
    Profile p;
    p.scenarios = {own("Флики"), own("Трекинг"), own("Реакция")};
    number_scenarios(p.scenarios);
    return p;
}

int size_of(const Scenario& s) {
    return s.stages.front().variants.front().target_size;
}

StudioState with_size(StudioState state, int size) {
    state.stages.front().variants.front().target_size = size;
    return state;
}

template <typename T>
int count(const std::vector<StudioRequest>& requests) {
    return static_cast<int>(std::ranges::count_if(
        requests, [](const StudioRequest& r) { return std::holds_alternative<T>(r); }));
}

TEST(Studio, SameScenarioOpensTheSameTab) {
    Profile p = three_own();
    Studio studio(p);
    EXPECT_EQ(studio.current(), -1);
    EXPECT_EQ(studio.scenario(), nullptr);
    ASSERT_TRUE(studio.open(1));
    ASSERT_TRUE(studio.open(2));
    EXPECT_EQ(studio.tab_count(), 2);
    EXPECT_EQ(studio.current(), 1);
    ASSERT_TRUE(studio.open(1));
    EXPECT_EQ(studio.tab_count(), 2);
    EXPECT_EQ(studio.current(), 0);
    EXPECT_EQ(studio.scenario()->name, "Флики");
    EXPECT_EQ(studio.tab_of(2), 1);
    EXPECT_EQ(studio.tab_scenario(1), 2);
    EXPECT_EQ(studio.tab_of(3), std::nullopt);
}

TEST(Studio, PresetAndMissingDoNotOpen) {
    Profile p = three_own();
    Studio studio(p);
    // Предустановленный не правится — только копией (D-109).
    EXPECT_FALSE(studio.open(p.presets.front().id));
    EXPECT_FALSE(studio.open(0));
    EXPECT_FALSE(studio.open(99));
    EXPECT_EQ(studio.tab_count(), 0);
}

TEST(Studio, ClosingKeepsTheScenarioAndSelectsTheNeighbour) {
    Profile p = three_own();
    Studio studio(p);
    for (int id = 1; id <= 3; ++id)
        studio.open(id);
    studio.select(1);
    studio.close(1);
    // Правая соседняя — «Реакция».
    EXPECT_EQ(studio.tab_count(), 2);
    EXPECT_EQ(studio.current(), 1);
    EXPECT_EQ(studio.scenario()->id, 3);
    EXPECT_NE(find_scenario(p, 2), nullptr);
    // Справа нет — левая.
    studio.close(1);
    EXPECT_EQ(studio.current(), 0);
    EXPECT_EQ(studio.scenario()->id, 1);
    // Закрыта не выбранная — выбранная та же.
    studio.open(3);
    studio.select(1);
    studio.close(0);
    EXPECT_EQ(studio.scenario()->id, 3);
    studio.close(0);
    EXPECT_EQ(studio.current(), -1);
    EXPECT_EQ(p.scenarios.size(), 3U);
}

TEST(Studio, EditIsAppliedAtOnceAndSaved) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    (void)studio.take_requests();
    ASSERT_TRUE(studio.apply(with_size(studio.state(), 60), "size"));
    EXPECT_EQ(size_of(*find_scenario(p, 1)), 60);
    EXPECT_EQ(count<SaveProfile>(studio.take_requests()), 1);
    // Код переписан.
    EXPECT_NE(studio.code().text().find("\"size\": 60"), std::string::npos);
    // То же — ничего.
    EXPECT_FALSE(studio.apply(studio.state(), "size"));
    EXPECT_TRUE(studio.take_requests().empty());
}

TEST(Studio, UndoAndRedoGoThroughTheTabHistory) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    EXPECT_FALSE(studio.can_undo());
    studio.apply(with_size(studio.state(), 50));
    studio.apply(with_size(studio.state(), 60));
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(size_of(*studio.scenario()), 50);
    EXPECT_NE(studio.code().text().find("\"size\": 50"), std::string::npos);
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(size_of(*studio.scenario()), 40);
    EXPECT_FALSE(studio.undo());
    ASSERT_TRUE(studio.redo());
    EXPECT_EQ(size_of(*studio.scenario()), 50);
    EXPECT_TRUE(studio.can_redo());
    // Новая правка после отмены — повтора нет.
    studio.apply(with_size(studio.state(), 30));
    EXPECT_FALSE(studio.can_redo());
    EXPECT_FALSE(studio.redo());
    EXPECT_EQ(count<SaveProfile>(studio.take_requests()), 6);
}

TEST(Studio, HistoryIsPerTab) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    studio.apply(with_size(studio.state(), 50));
    studio.open(2);
    EXPECT_FALSE(studio.can_undo());
    studio.apply(with_size(studio.state(), 30));
    studio.select(0);
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(size_of(*find_scenario(p, 1)), 40);
    EXPECT_EQ(size_of(*find_scenario(p, 2)), 30);
}

TEST(Studio, EditsWithTheSameKeyInARowAreOneEdit) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    StudioState s = studio.state();
    for (const char* text : {"Б", "Бы", "Быстро"}) {
        s.about.description = text;
        studio.apply(s, "description");
    }
    s.name = "Флики-2";
    studio.apply(s, "name");
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(studio.scenario()->name, "Флики");
    EXPECT_EQ(studio.scenario()->about.description, "Быстро");
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(studio.scenario()->about.description, "");
    EXPECT_FALSE(studio.can_undo());
    // После отмены и после break_merge — отдельно.
    studio.redo();
    s = studio.state();
    s.about.description = "Медленно";
    studio.apply(s, "description");
    studio.break_merge();
    s.about.description = "Медленнее";
    studio.apply(s, "description");
    studio.undo();
    EXPECT_EQ(studio.scenario()->about.description, "Медленно");
}

TEST(Studio, UndoRestoresTheNameExactly) {
    // Имя своего, как у предустановленного (профиль до D-109), — отмена
    // возвращает его как было, а не с номером.
    Profile p;
    Scenario s;
    s.name = scenario_title(p.presets.front());
    p.scenarios = {s};
    number_scenarios(p.scenarios);
    Studio studio(p);
    studio.open(1);
    StudioState state = studio.state();
    state.name = "Другое";
    ASSERT_TRUE(studio.apply(state));
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(studio.scenario()->name, s.name);
    ASSERT_TRUE(studio.redo());
    EXPECT_EQ(studio.scenario()->name, "Другое");
}

TEST(Studio, NameIsCleanAndWithoutRepeat) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    StudioState s = studio.state();
    // Пустое — прежнее.
    s.name = "   ";
    EXPECT_FALSE(studio.apply(s));
    EXPECT_EQ(studio.scenario()->name, "Флики");
    // Чужое — с номером, без повтора.
    s.name = "Трекинг";
    ASSERT_TRUE(studio.apply(s));
    EXPECT_NE(studio.scenario()->name, "Трекинг");
    EXPECT_EQ(studio.scenario()->name, free_name(p, "Трекинг", 1));
    EXPECT_EQ(studio.state().name, studio.scenario()->name);
}

TEST(Studio, ValidCodeIsAppliedWithoutRewritingTheText) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    Scenario changed = *studio.scenario();
    changed.stages.front().variants.front().target_size = 60;
    changed.about.description = "из кода";
    // Свой отступ игрока — четыре пробела: текст не переписывается.
    const std::string text = write_scenario_code(changed.name, changed.stages, changed.about);
    std::string spaced;
    for (const char c : text)
        spaced += c == '\n' ? std::string("\n  ") : std::string(1, c);
    studio.code().select_all();
    studio.code().paste(spaced);
    ASSERT_TRUE(studio.code_changed());
    EXPECT_EQ(size_of(*studio.scenario()), 60);
    EXPECT_EQ(studio.scenario()->about.description, "из кода");
    EXPECT_EQ(studio.code().text(), spaced);
    EXPECT_FALSE(studio.code_error());
    // Текст тот же — ничего.
    EXPECT_FALSE(studio.code_changed());
    // Отмена вкладки — прежний сценарий, код переписан.
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(size_of(*studio.scenario()), 40);
    const Scenario& s = *studio.scenario();
    EXPECT_EQ(studio.code().text(), write_scenario_code(s.name, s.stages, s.about));
}

TEST(Studio, CodeWithAnErrorIsNotApplied) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    const Scenario before = *studio.scenario();
    (void)studio.take_requests();
    studio.code().place(0, false);
    studio.code().type("x");
    EXPECT_FALSE(studio.code_changed());
    ASSERT_TRUE(studio.code_error());
    const CodeError error = studio.code_error().value_or(CodeError{});
    EXPECT_EQ(error.place.line, 1);
    EXPECT_FALSE(error.message.empty());
    EXPECT_EQ(*studio.scenario(), before);
    EXPECT_TRUE(studio.take_requests().empty());
    // Исправлено — ошибки нет; сценарий тот же — правки нет.
    studio.code().backspace();
    EXPECT_FALSE(studio.code_changed());
    EXPECT_FALSE(studio.code_error());
    EXPECT_FALSE(studio.can_undo());
}

TEST(Studio, CodeEditsInARowAreOneEditAndOtherWindowsSplitThem) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    for (const int size : {50, 60}) {
        Scenario s = *studio.scenario();
        s.stages.front().variants.front().target_size = size;
        studio.code().replace_all(write_scenario_code(s.name, s.stages, s.about), 0);
        ASSERT_TRUE(studio.code_changed());
    }
    StudioState s = studio.state();
    s.about.description = "окном";
    studio.apply(s, "description");
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(size_of(*studio.scenario()), 60);
    ASSERT_TRUE(studio.undo());
    EXPECT_EQ(size_of(*studio.scenario()), 40);
}

TEST(Studio, CodeWindowUndoIsAppliedLikeTyping) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    studio.apply(with_size(studio.state(), 60));
    // Правку окна «Опции» в коде отменяет и отмена окна «Код».
    ASSERT_TRUE(studio.code().undo());
    ASSERT_TRUE(studio.code_changed());
    EXPECT_EQ(size_of(*studio.scenario()), 40);
}

TEST(Studio, VersionGrowsOncePerOpening) {
    Profile p;
    p.scenarios = {own("Флики", 3)};
    number_scenarios(p.scenarios);
    Studio studio(p);
    studio.open(1);
    // Описание — не этапы: версия та же.
    StudioState s = studio.state();
    s.about.description = "описание";
    studio.apply(s);
    EXPECT_EQ(studio.scenario()->about.version, 3);
    studio.apply(with_size(studio.state(), 50));
    studio.apply(with_size(studio.state(), 60));
    EXPECT_EQ(studio.scenario()->about.version, 4);
    // Этапы — как при открытии: прежняя.
    studio.apply(with_size(studio.state(), 40));
    EXPECT_EQ(studio.scenario()->about.version, 3);
    studio.apply(with_size(studio.state(), 60));
    EXPECT_EQ(studio.scenario()->about.version, 4);
    // Версия из кода — не в счёт: её даёт вкладка.
    Scenario coded = *studio.scenario();
    coded.about.version = 9;
    studio.code().replace_all(write_scenario_code(coded.name, coded.stages, coded.about), 0);
    studio.code_changed();
    EXPECT_EQ(studio.scenario()->about.version, 4);
    // Новое открытие — от записанной.
    studio.close(0);
    studio.open(1);
    studio.apply(with_size(studio.state(), 30));
    EXPECT_EQ(studio.scenario()->about.version, 5);
}

TEST(Studio, CreateMakesAPinnedOwnScenarioInANewTab) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    StudioState s;
    s.name = "Флики";
    s.about.version = 7;
    const std::optional<int> id = studio.create(s);
    ASSERT_TRUE(id);
    EXPECT_EQ(studio.tab_count(), 2);
    EXPECT_EQ(studio.scenario()->id, id.value_or(0));
    EXPECT_NE(studio.scenario()->name, "Флики");
    EXPECT_EQ(studio.scenario()->about.version, 1);
    EXPECT_TRUE(is_pinned(p, id.value_or(0)));
    EXPECT_EQ(count<SaveProfile>(studio.take_requests()), 1);
    // Список своих полон — нет.
    while (std::cmp_less(p.scenarios.size(), kMaxScenarios))
        p.scenarios.push_back(own("ещё"));
    EXPECT_FALSE(studio.create({}));
    EXPECT_EQ(studio.tab_count(), 2);
}

TEST(Studio, CopyOfAPresetIsOwnAndOpened) {
    Profile p;
    Studio studio(p);
    const std::optional<int> id = studio.copy(0);
    ASSERT_TRUE(id);
    EXPECT_GT(id.value_or(0), 0);
    EXPECT_EQ(studio.scenario()->id, id.value_or(0));
    EXPECT_FALSE(studio.scenario()->builtin);
    EXPECT_TRUE(is_pinned(p, id.value_or(0)));
    EXPECT_FALSE(studio.copy(-1));
}

TEST(Studio, RemoveDeletesTheScenarioAndClosesItsTab) {
    Profile p = three_own();
    pin(p, 2);
    Studio studio(p);
    studio.open(1);
    studio.open(2);
    studio.apply(with_size(studio.state(), 60));
    (void)studio.take_requests();
    studio.remove(2);
    EXPECT_EQ(find_scenario(p, 2), nullptr);
    EXPECT_FALSE(is_pinned(p, 2));
    EXPECT_EQ(studio.tab_count(), 1);
    EXPECT_EQ(studio.scenario()->id, 1);
    const std::vector<StudioRequest> r = studio.take_requests();
    EXPECT_EQ(count<ScenarioDeleted>(r), 1);
    EXPECT_EQ(count<SaveProfile>(r), 1);
    // Наборы удалённого не переносятся: каталог — прочь с ним.
    EXPECT_EQ(count<ScenarioChanged>(r), 0);
    // Предустановленный не удаляется.
    studio.remove(p.presets.front().id);
    EXPECT_TRUE(studio.take_requests().empty());
}

TEST(Studio, SetsNoLongerPlayedGoOnSettle) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    const MeasureOptions first = played_sets(*studio.scenario()).front();
    studio.apply(with_size(studio.state(), 50));
    studio.apply(with_size(studio.state(), 60));
    // Пока правят — реплеи на месте.
    EXPECT_EQ(count<ScenarioChanged>(studio.take_requests()), 0);
    studio.settle();
    std::vector<StudioRequest> r = studio.take_requests();
    ASSERT_EQ(count<ScenarioChanged>(r), 1);
    const auto& changed = std::get<ScenarioChanged>(r.front());
    EXPECT_EQ(changed.scenario, 1);
    ASSERT_EQ(changed.gone.size(), 1U);
    EXPECT_EQ(options_key(changed.gone.front()), options_key(first));
    // Второй раз — нечего.
    studio.settle();
    EXPECT_TRUE(studio.take_requests().empty());
    // Закрытие вкладки — тоже settle.
    studio.apply(with_size(studio.state(), 30));
    (void)studio.take_requests();
    studio.close(0);
    r = studio.take_requests();
    ASSERT_EQ(count<ScenarioChanged>(r), 1);
}

TEST(Studio, HistoryKeepsTheLastEdits) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    StudioState s = studio.state();
    for (int i = 0; i < kMaxUndo + 10; ++i) {
        s.about.description = std::to_string(i);
        studio.apply(s);
    }
    int undone = 0;
    while (studio.undo())
        ++undone;
    EXPECT_EQ(undone, kMaxUndo);
    EXPECT_EQ(studio.scenario()->about.description, "9");
}

TEST(Studio, WithoutTabsNothingHappens) {
    Profile p = three_own();
    Studio studio(p);
    EXPECT_EQ(studio.state(), StudioState{});
    EXPECT_FALSE(studio.apply(with_size(studio.state(), 60)));
    EXPECT_FALSE(studio.undo());
    EXPECT_FALSE(studio.redo());
    EXPECT_TRUE(studio.code().text().empty());
    EXPECT_FALSE(studio.code_changed());
    EXPECT_FALSE(studio.code_error());
    studio.close(0);
    studio.select(3);
    EXPECT_EQ(studio.current(), -1);
    EXPECT_TRUE(studio.take_requests().empty());
}

TEST(Studio, ResetClosesAllTabs) {
    Profile p = three_own();
    Studio studio(p);
    studio.open(1);
    studio.open(2);
    studio.reset();
    EXPECT_EQ(studio.tab_count(), 0);
    EXPECT_EQ(studio.current(), -1);
}

}  // namespace
}  // namespace aim::core
