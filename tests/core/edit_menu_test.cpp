// Команды правки окна «Код» (D-111): сочетания с Ctrl, доступность,
// вырезать, копировать, вставить, автоформат, отмена; контекстное меню —
// место у края и щелчки.

#include "core/edit_menu.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace aim::core {
namespace {

TEST(EditMenu, ShortcutsWithCtrl) {
    EXPECT_EQ(edit_shortcut('x', false), EditCommand::Cut);
    EXPECT_EQ(edit_shortcut('C', false), EditCommand::Copy);
    EXPECT_EQ(edit_shortcut('v', false), EditCommand::Paste);
    EXPECT_EQ(edit_shortcut('a', false), EditCommand::SelectAll);
    EXPECT_EQ(edit_shortcut('z', false), EditCommand::Undo);
    EXPECT_EQ(edit_shortcut('z', true), EditCommand::Redo) << "Ctrl+Shift+Z";
    EXPECT_EQ(edit_shortcut('y', false), EditCommand::Redo);
    EXPECT_FALSE(edit_shortcut('q', false).has_value());
}

TEST(EditMenu, CommandsChangeTextAndClipboard) {
    TextEdit edit("abc");
    EXPECT_FALSE(command_enabled(EditCommand::Copy, edit, false)) << "без выделения";
    EXPECT_FALSE(command_enabled(EditCommand::Paste, edit, false)) << "буфер пуст";
    EXPECT_FALSE(command_enabled(EditCommand::Undo, edit, true));
    EXPECT_TRUE(command_enabled(EditCommand::SelectAll, edit, false));
    EXPECT_FALSE(run_command(EditCommand::Copy, edit, "").clipboard.has_value())
        << "недоступная — ничего";

    edit.select(0, 2);
    EXPECT_EQ(run_command(EditCommand::Copy, edit, "").clipboard, "ab");
    EXPECT_EQ(edit.text(), "abc");
    EXPECT_EQ(run_command(EditCommand::Cut, edit, "").clipboard, "ab");
    EXPECT_EQ(edit.text(), "c");
    (void)run_command(EditCommand::Paste, edit, "xy");
    EXPECT_EQ(edit.text(), "xyc");
    (void)run_command(EditCommand::Undo, edit, "");
    EXPECT_EQ(edit.text(), "c");
    (void)run_command(EditCommand::Redo, edit, "");
    EXPECT_EQ(edit.text(), "xyc");
    (void)run_command(EditCommand::SelectAll, edit, "");
    EXPECT_EQ(edit.selected(), "xyc");
}

TEST(EditMenu, FormatRewritesOrSaysTheError) {
    TextEdit edit(R"({"stages":[{"variants":[{"stimulus":"screen"}]}],"name":"x","dpaim":1})");
    const EditOutcome done = run_command(EditCommand::Format, edit, "");
    EXPECT_FALSE(done.error);
    EXPECT_TRUE(edit.text().starts_with("{\n  \"dpaim\": 1,\n  \"name\": \"x\",\n")) << edit.text();
    (void)run_command(EditCommand::Undo, edit, "");
    EXPECT_TRUE(edit.text().starts_with("{\"stages\"")) << "автоформат — одной правкой";

    TextEdit broken("{\"dpaim\": 1");
    const EditOutcome bad = run_command(EditCommand::Format, broken, "");
    ASSERT_TRUE(bad.error);
    EXPECT_EQ(broken.text(), "{\"dpaim\": 1") << "с ошибкой — текст прежний";
}

TEST(EditMenu, OpensInsideBoundsAndClicks) {
    TextEdit edit("abc");
    edit.select(0, 1);
    EditMenu menu;
    EXPECT_FALSE(menu.is_open());
    const Rect bounds{0, 0, 800, 600};
    menu.open({.x = 100, .y = 100}, bounds, edit, false);
    ASSERT_TRUE(menu.is_open());
    ASSERT_EQ(menu.rows().size(), 6U);
    EXPECT_EQ(menu.frame().x1, 100);
    EXPECT_EQ(menu.frame().y1, 100);
    std::vector<std::string> labels;
    for (const EditMenuRow& r : menu.rows())
        labels.emplace_back(command_label(r.command));
    EXPECT_EQ(labels,
              (std::vector<std::string>{"Вырезать", "Копировать", "Вставить", "Выделить всё",
                                        "Форматировать", "Копировать синтаксис для ИИ"}));
    EXPECT_TRUE(menu.rows()[0].enabled);
    EXPECT_FALSE(menu.rows()[2].enabled) << "буфер пуст — «Вставить» недоступна";

    // У правого нижнего края — левее и выше точки.
    menu.open({.x = 790, .y = 590}, bounds, edit, true);
    EXPECT_EQ(menu.frame().x2, 790);
    EXPECT_LE(menu.frame().y2, 590);
    EXPECT_GE(menu.frame().y1, 0);
    // Тесно и так — к краю, не за него.
    menu.open({.x = 10, .y = 10}, Rect{0, 0, 100, 50}, edit, true);
    EXPECT_EQ(menu.frame().x1, 0);
    EXPECT_EQ(menu.frame().y1, 0);

    // Щелчки: недоступная — меню открыто; доступная — команда и закрыто;
    // мимо — закрыто.
    menu.open({.x = 100, .y = 100}, bounds, edit, false);
    const auto center = [&](int i) {
        const Rect& r = menu.rows()[static_cast<std::size_t>(i)].rect;
        return Vec2{.x = (r.x1 + r.x2) / 2.0, .y = (r.y1 + r.y2) / 2.0};
    };
    EXPECT_EQ(menu.row_at(center(1)), 1);
    EXPECT_FALSE(menu.click(center(2)).has_value());
    EXPECT_TRUE(menu.is_open());
    EXPECT_EQ(menu.click(center(1)), EditCommand::Copy);
    EXPECT_FALSE(menu.is_open());
    menu.open({.x = 100, .y = 100}, bounds, edit, false);
    EXPECT_FALSE(menu.click({.x = 5, .y = 5}).has_value());
    EXPECT_FALSE(menu.is_open());
    EXPECT_EQ(menu.row_at({.x = 5, .y = 5}), -1);
}

}  // namespace
}  // namespace aim::core
