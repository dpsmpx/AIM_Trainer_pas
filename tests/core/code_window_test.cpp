// Окно «Код» (D-110, D-111) без окна: место кнопок, номеров строк и
// ошибки, видимые куски строк, щелчки и выделение, клавиши правки, буфер
// обмена, подсказки, заготовки, контекстное меню, прокрутка; правка текста
// применяется к сценарию вкладки, код с ошибкой — нет.

#include "core/code_window.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/ai_syntax.h"
#include "core/scenario_code.h"
#include "core/studio_screen.h"

namespace aim::core {
namespace {

const Measure kMeasure = [](std::string_view s) { return utf8_length(s) * 7; };
constexpr Rect kContent{0, 0, 600, 400};
constexpr CodeMetrics kMetrics{.char_width = 8.0, .line_height = 16};

Vec2 center(const Rect& r) {
    return {.x = (r.x1 + r.x2) / 2.0, .y = (r.y1 + r.y2) / 2.0};
}

KeyInput press(Key k, bool shift = false, bool ctrl = false) {
    return {.key = k, .time = 0, .letter = 0, .shift = shift, .ctrl = ctrl};
}

KeyInput ctrl(char letter, bool shift = false) {
    return {.key = Key::Shortcut, .time = 0, .letter = letter, .shift = shift, .ctrl = true};
}

TEST(CodeRuns, VisibleColumnsByCharacters) {
    const std::vector<CodeRun> all = code_runs(R"(  "size": 40,)", 0, 100);
    ASSERT_EQ(all.size(), 4U);
    EXPECT_EQ(all[0], (CodeRun{.column = 2, .text = "\"size\"", .token = CodeToken::Key}));
    EXPECT_EQ(all[2], (CodeRun{.column = 10, .text = "40", .token = CodeToken::Number}));
    // Окно столбцов [4, 9): ключ обрезан слева, число — за краем.
    const std::vector<CodeRun> part = code_runs(R"(  "size": 40,)", 4, 5);
    ASSERT_EQ(part.size(), 2U);
    EXPECT_EQ(part[0], (CodeRun{.column = 4, .text = "ize\"", .token = CodeToken::Key}));
    EXPECT_EQ(part[1].text, ":");
    // Кириллица — по знакам, а не по байтам.
    const std::vector<CodeRun> name = code_runs(R"("name": "Флики")", 9, 3);
    ASSERT_EQ(name.size(), 1U);
    EXPECT_EQ(name[0].text, "Фли");
    EXPECT_TRUE(code_runs("", 0, 10).empty());
    EXPECT_TRUE(code_runs("{}", 0, 0).empty());
}

class CodeWindowTest : public ::testing::Test {
protected:
    CodeWindowTest() {
        Scenario s;
        s.name = "Флики";
        profile_.scenarios = {s};
        number_scenarios(profile_.scenarios);
        studio_.open(1);
        window_.set_metrics(kMetrics);
        window_.set_clipboard({.text = [this] { return clipboard_; },
                               .set_text = [this](std::string_view t) { clipboard_ = t; }});
    }

    [[nodiscard]] CodeLayout layout() const { return window_.layout(kContent, studio_, kMeasure); }
    [[nodiscard]] const std::string& code() const { return studio_.code().text(); }
    [[nodiscard]] int size() const {
        return find_scenario(profile_, 1)->stages.front().variants.front().target_size;
    }
    // Точка знака at на экране — середина его клетки.
    [[nodiscard]] Vec2 point_of(std::size_t at) const {
        const Vec2 p = window_.place_of(studio_.code(), layout(), at);
        return {.x = p.x + 1, .y = p.y + kMetrics.line_height / 2.0};
    }
    void click(Vec2 p, MouseButton b = MouseButton::Left, Nanoseconds t = 0) {
        window_.click(studio_, {.button = b, .position = p, .time = t, .raw = false}, kContent,
                      kMeasure);
    }
    bool key(const KeyInput& k) { return window_.key(studio_, k, kContent, kMeasure); }
    void type(const std::string& s) {
        window_.text(studio_, {.text = s, .time = 0}, kContent, kMeasure);
    }
    // Выделить первое text в коде.
    void select(std::string_view text) {
        const std::size_t at = code().find(text);
        ASSERT_NE(at, std::string::npos) << text;
        studio_.code().select(at, at + text.size());
    }
    // Выделить число — значение размера цели.
    void select_size() {
        const std::size_t key = code().find("\"size\": ");
        ASSERT_NE(key, std::string::npos);
        const std::size_t at = key + 8;
        studio_.code().select(at, code().find_first_not_of("0123456789", at));
    }
    [[nodiscard]] Rect button(CodeButton b) const {
        for (const auto& [button, rect] : layout().buttons)
            if (button == b) return rect;
        return {};
    }

    Profile profile_;
    Studio studio_{profile_};
    CodeWindow window_;
    std::string clipboard_;
};

TEST_F(CodeWindowTest, LayoutHasButtonsNumbersTextAndErrorWhenThereIsOne) {
    CodeLayout l = layout();
    EXPECT_EQ(l.buttons.size(), static_cast<std::size_t>(kCodeButtons));
    for (const auto& [b, r] : l.buttons) {
        EXPECT_LE(r.y2, kContent.y1 + kCodeBar);
        EXPECT_LE(r.x2, kContent.x2);
    }
    EXPECT_EQ(l.gutter.y1, kCodeBar);
    EXPECT_EQ(l.text.x1, l.gutter.x2 + 2);
    EXPECT_EQ(l.text.y2, kContent.y2) << "без ошибки — текст до низа";
    EXPECT_EQ(l.rows, (kContent.y2 - kCodeBar) / kMetrics.line_height);
    EXPECT_GT(l.columns, 40);
    type("x");
    ASSERT_TRUE(studio_.code_error());
    l = layout();
    EXPECT_LT(l.text.y2, kContent.y2);
    EXPECT_EQ(l.error.y2, kContent.y2);
    // Узкое окно — кнопок меньше, текст на месте.
    const CodeLayout narrow = window_.layout({0, 0, 160, 200}, studio_, kMeasure);
    EXPECT_LT(narrow.buttons.size(), static_cast<std::size_t>(kCodeButtons));
    EXPECT_GE(narrow.columns, 1);
}

TEST_F(CodeWindowTest, TypingAValueAppliesIt) {
    select_size();
    EXPECT_EQ(studio_.code().selected(), "40");
    type("5");
    EXPECT_TRUE(studio_.code_error()) << "строго: 5 — вне границ, ошибка";
    EXPECT_EQ(size(), 40) << "с ошибкой — не применён";
    type("0");
    EXPECT_FALSE(studio_.code_error());
    EXPECT_EQ(size(), 50);
}

TEST_F(CodeWindowTest, ClicksPlaceTheCaretAndSelectWordAndLine) {
    const std::size_t at = code().find("\"size\"");
    click(point_of(at + 1), MouseButton::Left, ms(10));
    EXPECT_EQ(studio_.code().caret(), at + 1);
    EXPECT_FALSE(studio_.code().has_selection());
    click(point_of(at + 1), MouseButton::Left, ms(200));
    EXPECT_EQ(studio_.code().selected(), "size") << "двойной — слово";
    click(point_of(at + 1), MouseButton::Left, ms(400));
    EXPECT_NE(studio_.code().selected().find("\"size\": 40"), std::string::npos)
        << "тройной — строка";
    // Не вскоре — снова одиночный.
    click(point_of(at + 1), MouseButton::Left, ms(2000));
    EXPECT_FALSE(studio_.code().has_selection());
}

TEST_F(CodeWindowTest, DragSelects) {
    const std::size_t at = code().find("\"size\"");
    click(point_of(at));
    EXPECT_TRUE(window_.selecting());
    window_.drag(studio_, point_of(at + 6), true, kContent, kMeasure);
    EXPECT_EQ(studio_.code().selected(), "\"size\"");
    window_.drag(studio_, point_of(at + 6), false, kContent, kMeasure);
    EXPECT_FALSE(window_.selecting());
}

TEST_F(CodeWindowTest, KeysMoveAndEdit) {
    const std::size_t at = code().find("\"size\"");
    studio_.code().place(at, false);
    EXPECT_TRUE(key(press(Key::Right)));
    EXPECT_EQ(studio_.code().caret(), at + 1);
    key(press(Key::Right, true));
    EXPECT_EQ(studio_.code().selected(), "s") << "Shift — выделение";
    key(press(Key::Home));
    key(press(Key::End, false, true));
    EXPECT_EQ(studio_.code().caret(), code().size()) << "Ctrl+End — конец текста";
    key(press(Key::Home, false, true));
    EXPECT_EQ(studio_.code().caret(), 0U);
    // Правка с ошибкой — не применяется; Ctrl+Z окна — назад, код годен.
    key(press(Key::Delete));
    EXPECT_TRUE(studio_.code_error());
    key(ctrl('z'));
    EXPECT_FALSE(studio_.code_error());
    // Esc без подсказок и меню — не окну.
    EXPECT_FALSE(key(press(Key::Escape)));
    // Буквы — текстом, клавиши R и M окно глотает.
    EXPECT_TRUE(key(press(Key::R)));
    EXPECT_EQ(studio_.code().caret(), 0U);
}

TEST_F(CodeWindowTest, ClipboardCutCopyAndPasteFormats) {
    select_size();
    key(ctrl('c'));
    EXPECT_EQ(clipboard_, "40");
    key(ctrl('x'));
    EXPECT_EQ(clipboard_, "40");
    EXPECT_TRUE(studio_.code_error());
    key(ctrl('v'));
    EXPECT_FALSE(studio_.code_error());
    EXPECT_EQ(size(), 40);
    // Вставка кода одной строкой — переформатирована (D-111).
    clipboard_ = R"({"dpaim": 1, "name": "Вставка", "stages": [{"variants": [{"size": 30}]}]})";
    key(ctrl('a'));
    key(ctrl('v'));
    EXPECT_EQ(find_scenario(profile_, 1)->name, "Вставка");
    EXPECT_EQ(size(), 30);
    EXPECT_EQ(code(), format_scenario_code(clipboard_).text);
    // Пустой буфер — ничего.
    clipboard_.clear();
    const std::string before = code();
    key(ctrl('v'));
    EXPECT_EQ(code(), before);
}

TEST_F(CodeWindowTest, HintsOpenPickAndInsert) {
    // Первое место, где есть подсказки.
    std::size_t at = 0;
    while (at < code().size() && code_hints(code(), at).empty())
        ++at;
    ASSERT_LT(at, code().size());
    const std::vector<CodeHint> expected = code_hints(code(), at);
    studio_.code().place(at, false);
    EXPECT_TRUE(key(press(Key::Space, false, true))) << "Ctrl+Space";
    ASSERT_TRUE(window_.hints_open());
    EXPECT_EQ(window_.hints().size(), expected.size());
    EXPECT_FALSE(window_.hint_rows(kContent, studio_, kMeasure).empty());
    if (expected.size() > 1) {
        key(press(Key::Down));
        EXPECT_EQ(window_.hint(), 1);
        key(press(Key::Up));
    }
    EXPECT_EQ(window_.hint(), 0);
    // Esc — закрыть, клавиша окну.
    EXPECT_TRUE(key(press(Key::Escape)));
    EXPECT_FALSE(window_.hints_open());
    key(press(Key::Space, false, true));
    const std::uint64_t revision = studio_.code().revision();
    key(press(Key::Enter));
    EXPECT_FALSE(window_.hints_open());
    EXPECT_NE(studio_.code().revision(), revision);
    EXPECT_NE(code().find(expected.front().label), std::string::npos);
}

TEST_F(CodeWindowTest, HintClickInserts) {
    std::size_t at = 0;
    while (at < code().size() && code_hints(code(), at).empty())
        ++at;
    studio_.code().place(at, false);
    key(press(Key::Space, false, true));
    const std::vector<Rect> rows = window_.hint_rows(kContent, studio_, kMeasure);
    ASSERT_FALSE(rows.empty());
    const std::uint64_t revision = studio_.code().revision();
    click(center(rows.front()));
    EXPECT_FALSE(window_.hints_open());
    EXPECT_NE(studio_.code().revision(), revision);
}

TEST_F(CodeWindowTest, SnippetAndFormatButtons) {
    click(center(button(CodeButton::Stage)));
    EXPECT_EQ(find_scenario(profile_, 1)->stages.size(), 2U);
    // Код с ошибкой заготовка не трогает.
    studio_.code().place(0, false);
    type("x");
    const std::string broken = code();
    click(center(button(CodeButton::Variant)));
    EXPECT_EQ(code(), broken);
    key(press(Key::Backspace));
    EXPECT_FALSE(studio_.code_error());
    // Свой отступ — «Форматировать» возвращает автоформат.
    studio_.code().place(code().find("\"name\""), false);
    type(" ");
    EXPECT_FALSE(studio_.code_error());
    click(center(button(CodeButton::Format)));
    EXPECT_EQ(code(), format_scenario_code(code()).text);
    EXPECT_EQ(code().find("   \"name\""), std::string::npos);
}

TEST_F(CodeWindowTest, SyntaxForAiGoesToTheClipboard) {
    // «Синтаксис для ИИ» (D-111): кнопкой и из меню — описание языка в
    // буфер, игроку — уведомление один раз; код не меняется.
    const std::string before = code();
    click(center(button(CodeButton::Syntax)));
    EXPECT_EQ(clipboard_, ai_syntax());
    EXPECT_EQ(code(), before);
    EXPECT_TRUE(window_.take_syntax_copied());
    EXPECT_FALSE(window_.take_syntax_copied());
    clipboard_.clear();
    click(point_of(code().find("\"size\"")), MouseButton::Right);
    const auto& rows = window_.menu().rows();
    const auto syntax = std::ranges::find(rows, EditCommand::Syntax, &EditMenuRow::command);
    ASSERT_NE(syntax, rows.end());
    EXPECT_TRUE(syntax->enabled);
    click(center(syntax->rect));
    EXPECT_EQ(clipboard_, ai_syntax());
    EXPECT_TRUE(window_.take_syntax_copied());
}

TEST_F(CodeWindowTest, ContextMenuRunsCommands) {
    click(point_of(code().find("\"size\"")), MouseButton::Right);
    ASSERT_TRUE(window_.menu().is_open());
    const auto& rows = window_.menu().rows();
    const auto all = std::ranges::find(rows, EditCommand::SelectAll, &EditMenuRow::command);
    ASSERT_NE(all, rows.end());
    click(center(all->rect));
    EXPECT_FALSE(window_.menu().is_open());
    EXPECT_EQ(studio_.code().selected(), code());
    // ПКМ по кнопкам — меню нет; Esc закрывает открытое.
    click(center(button(CodeButton::Stage)), MouseButton::Right);
    EXPECT_FALSE(window_.menu().is_open());
    // После «Выделить всё» курсор — в конце, окно прокручено к нему.
    const CodeLayout l = layout();
    click({.x = l.text.x1 + 5.0, .y = l.text.y1 + 5.0}, MouseButton::Right);
    ASSERT_TRUE(window_.menu().is_open());
    EXPECT_TRUE(key(press(Key::Escape)));
    EXPECT_FALSE(window_.menu().is_open());
}

TEST_F(CodeWindowTest, ScrollFollowsTheCaretAndTheWheel) {
    // Длинный код: этапов много — строк больше, чем на виду.
    for (int i = 0; i < 6; ++i)
        click(center(button(CodeButton::Stage)));
    const CodeLayout l = layout();
    ASSERT_GT(studio_.code().line_count(), l.rows);
    key(press(Key::End, false, true));
    EXPECT_GT(window_.scroll_line(), 0) << "курсор на виду";
    EXPECT_GE(studio_.code().line_count() - 1, window_.scroll_line());
    key(press(Key::Home, false, true));
    EXPECT_EQ(window_.scroll_line(), 0);
    window_.wheel(studio_, {.y = -1, .time = 0}, kContent, kMeasure);
    EXPECT_EQ(window_.scroll_line(), kCodeWheelLines);
    window_.wheel(studio_, {.y = 100, .time = 0}, kContent, kMeasure);
    EXPECT_EQ(window_.scroll_line(), 0);
    window_.reset();
    EXPECT_EQ(window_.scroll_line(), 0);
}

// ---- В «Конструкторе» ----

class StudioCodeTest : public ::testing::Test {
protected:
    StudioCodeTest() {
        Scenario s;
        s.name = "Флики";
        profile_.scenarios = {s};
        number_scenarios(profile_.scenarios);
        screen_.set_field({.w = 1000, .h = 700});
        screen_.set_code_metrics(kMetrics);
        screen_.studio().open(1);
        screen_.enter();
    }
    void click_code() {
        const std::optional<Rect> code = screen_.code_content();
        ASSERT_TRUE(code);
        screen_.click({.button = MouseButton::Left,
                       .position = {.x = code.value_or(Rect{}).x1 + 60.0,
                                    .y = code.value_or(Rect{}).y1 + 40.0},
                       .time = 0,
                       .raw = false});
    }

    Profile profile_;
    StudioScreen screen_{profile_};
};

TEST_F(StudioCodeTest, ClickFocusesTheCodeAndTakesText) {
    EXPECT_FALSE(screen_.wants_text());
    click_code();
    EXPECT_EQ(screen_.focus(), DockWindow::Code);
    EXPECT_TRUE(screen_.wants_text());
    const std::string before = screen_.studio().code().text();
    screen_.text({.text = "x", .time = 0});
    EXPECT_NE(screen_.studio().code().text(), before);
    EXPECT_TRUE(screen_.studio().code_error());
    // Ctrl+Z при фокусе на коде — отмена правки текста, а не вкладки.
    screen_.key(ctrl('z'));
    EXPECT_EQ(screen_.studio().code().text(), before);
    EXPECT_FALSE(screen_.studio().code_error());
    // Esc с открытыми подсказками — закрыть их, а не экран.
    screen_.key(press(Key::Space, false, true));
    if (screen_.code().hints_open()) {
        EXPECT_EQ(screen_.key(press(Key::Escape)), StudioAction::None);
        EXPECT_FALSE(screen_.code().hints_open());
    }
    EXPECT_EQ(screen_.key(press(Key::Escape)), StudioAction::Close);
}

TEST_F(StudioCodeTest, CollapsedCodeTakesNothing) {
    click_code();
    const StudioView v = screen_.view();
    const auto code = std::ranges::find(v.dock.panes, DockWindow::Code, &DockPane::window);
    screen_.click(
        {.button = MouseButton::Left, .position = center(code->collapse), .time = 0, .raw = false});
    EXPECT_FALSE(screen_.code_content());
    EXPECT_FALSE(screen_.wants_text());
}

TEST_F(StudioCodeTest, WheelOverTheCodeScrollsIt) {
    StudioState s = screen_.studio().state();
    for (int i = 0; i < 10; ++i)
        s.stages.push_back(s.stages.front());
    screen_.studio().apply(s);
    const std::optional<Rect> code = screen_.code_content();
    ASSERT_TRUE(code);
    screen_.drag(center(code.value_or(Rect{})), false);
    screen_.wheel({.y = -1, .time = 0});
    EXPECT_EQ(screen_.code().scroll_line(), kCodeWheelLines);
    // Не над кодом — не его.
    screen_.drag({.x = 1, .y = 1}, false);
    screen_.wheel({.y = -1, .time = 0});
    EXPECT_EQ(screen_.code().scroll_line(), kCodeWheelLines);
}

}  // namespace
}  // namespace aim::core
