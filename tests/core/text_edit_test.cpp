// Правка текста окна «Код» (D-110, D-111): курсор и выделение, знаки
// UTF-8, ввод с парами и автоотступом, Tab, Backspace, вставка, отмена и
// повтор.

#include "core/text_edit.h"

#include <gtest/gtest.h>

#include <array>
#include <random>
#include <string>

namespace aim::core {
namespace {

// Текст с курсором в «|»: правка начинается с него.
TextEdit at_bar(std::string text) {
    const std::size_t bar = text.find('|');
    text.erase(bar, 1);
    TextEdit e(text);
    e.place(bar, false);
    return e;
}

// Текст правки с курсором «|».
std::string shown(const TextEdit& e) {
    std::string out = e.text();
    out.insert(e.caret(), "|");
    return out;
}

TEST(TextEdit, LinesPositionsAndUtf8) {
    TextEdit e("ab\nэтап\n");
    EXPECT_EQ(e.line_count(), 3);
    EXPECT_EQ(e.line(1), "этап");
    EXPECT_EQ(e.line(2), "");
    EXPECT_EQ(e.line(7), "");
    const std::size_t p = e.text().find("ап");
    EXPECT_EQ(e.position(p), (LineColumn{.line = 1, .column = 2})) << "столбец — в знаках";
    EXPECT_EQ(e.offset({.line = 1, .column = 2}), p);
    EXPECT_EQ(e.offset({.line = 1, .column = 99}), e.text().find("\n", 3)) << "к концу строки";
    EXPECT_EQ(e.offset({.line = 9, .column = 0}), e.text().size());
    // Перевод строки Windows — «\n».
    EXPECT_EQ(TextEdit("a\r\nb\rc").text(), "a\nb\nc");
    // Курсор не встаёт посреди знака.
    e.place(p + 1, false);
    EXPECT_EQ(e.caret(), p);
}

TEST(TextEdit, MovesByCharsWordsAndLines) {
    TextEdit e = at_bar("  \"size\": 40,|\n}");
    e.move(Motion::Left, false);
    EXPECT_EQ(shown(e), "  \"size\": 40|,\n}");
    e.move(Motion::WordLeft, false);
    EXPECT_EQ(shown(e), "  \"size\": |40,\n}");
    e.move(Motion::WordLeft, false);
    EXPECT_EQ(shown(e), "  \"size|\": 40,\n}") << "знаки «\":» — одним рядом";
    e.move(Motion::Home, false);
    EXPECT_EQ(shown(e), "  |\"size\": 40,\n}") << "к первому знаку";
    e.move(Motion::Home, false);
    EXPECT_EQ(shown(e), "|  \"size\": 40,\n}") << "оттуда — к началу";
    e.move(Motion::WordRight, false);
    EXPECT_EQ(shown(e), "  \"|size\": 40,\n}");
    e.move(Motion::End, false);
    EXPECT_EQ(shown(e), "  \"size\": 40,|\n}");
    e.move(Motion::DocStart, false);
    EXPECT_EQ(e.caret(), 0U);
    e.move(Motion::Up, false);
    EXPECT_EQ(e.caret(), 0U);
    e.move(Motion::PageDown, false, 5);
    EXPECT_EQ(e.caret(), e.text().size());
    // ↑ и ↓ помнят столбец через короткую строку.
    TextEdit lines = at_bar("abcd|ef\nab\nabcdef");
    lines.move(Motion::Down, false);
    EXPECT_EQ(shown(lines), "abcdef\nab|\nabcdef");
    lines.move(Motion::Down, false);
    EXPECT_EQ(shown(lines), "abcdef\nab\nabcd|ef");
    lines.move(Motion::PageUp, false, 10);
    EXPECT_EQ(lines.caret(), 0U) << "выше первой — в начало";
}

TEST(TextEdit, SelectsWithShiftMouseAndClicks) {
    TextEdit e = at_bar("{\"stimulus\": \"scr|een\"}");
    e.move(Motion::Right, true);
    e.move(Motion::Right, true);
    EXPECT_EQ(e.selected(), "ee");
    e.move(Motion::Left, false);
    EXPECT_FALSE(e.has_selection());
    EXPECT_EQ(shown(e), "{\"stimulus\": \"scr|een\"}") << "← при выделении — к его началу";
    e.select_word(e.caret());
    EXPECT_EQ(e.selected(), "screen");
    e.select_word(e.text().find(':'));
    EXPECT_EQ(e.selected(), ":");
    e.place(1, false);
    e.place(11, true);  // перетаскивание
    EXPECT_EQ(e.selected(), "\"stimulus\"");
    EXPECT_EQ(e.selection(), (std::pair<std::size_t, std::size_t>{1, 11}));
    e.select_all();
    EXPECT_EQ(e.selected(), e.text());
    TextEdit lines("a\nbb\nc");
    lines.select_line(3);
    EXPECT_EQ(lines.selected(), "bb\n");
}

TEST(TextEdit, TypesWithPairsAndSkipsClosers) {
    TextEdit e = at_bar("|");
    e.type("{");
    EXPECT_EQ(shown(e), "{|}");
    e.type("\"");
    EXPECT_EQ(shown(e), "{\"|\"}");
    e.type("size");
    e.type("\"");
    EXPECT_EQ(shown(e), "{\"size\"|}") << "шаг через закрывающую кавычку";
    e.type(":");
    e.type(" ");
    e.type("[");
    e.type("]");
    EXPECT_EQ(shown(e), "{\"size\": []|}");
    e.type("}");
    EXPECT_EQ(shown(e), "{\"size\": []}|");
    // Перед словом пары нет: скобка только одна.
    TextEdit word = at_bar("|abc");
    word.type("[");
    EXPECT_EQ(shown(word), "[|abc");
    // Внутри строки кавычка — закрывающая, без пары.
    TextEdit inside = at_bar("\"a|b\"");
    inside.type("\"");
    EXPECT_EQ(shown(inside), "\"a\"|b\"");
    // Выделение — в пару.
    TextEdit wrap("abc");
    wrap.select_all();
    wrap.type("\"");
    EXPECT_EQ(wrap.text(), "\"abc\"");
    // Управляющие знаки — мимо; знак UTF-8 — целиком.
    TextEdit mixed = at_bar("|");
    mixed.type("a\x01\tб");
    EXPECT_EQ(mixed.text(), "a  б");
}

TEST(TextEdit, EnterIndentsAndOpensBlocks) {
    TextEdit e = at_bar("{|}");
    e.enter();
    EXPECT_EQ(shown(e), "{\n  |\n}");
    e.type("\"stages\": ");
    e.type("[");
    EXPECT_EQ(shown(e), "{\n  \"stages\": [|]\n}");
    e.enter();
    EXPECT_EQ(shown(e), "{\n  \"stages\": [\n    |\n  ]\n}");
    e.type("1,");
    e.enter();
    EXPECT_EQ(shown(e), "{\n  \"stages\": [\n    1,\n    |\n  ]\n}") << "отступ строки";
    // Перед закрывающей — на ступень левее; пробелы на краях — прочь.
    TextEdit close = at_bar("  {\"a\": 1   |}");
    close.enter();
    EXPECT_EQ(shown(close), "  {\"a\": 1\n|}");
    // «}» в отступе — сам к ступени выше.
    TextEdit dedent = at_bar("{\n  \"a\": 1\n  |");
    dedent.type("}");
    EXPECT_EQ(shown(dedent), "{\n  \"a\": 1\n}|");
}

TEST(TextEdit, TabIndentsSelectedLines) {
    TextEdit e = at_bar("a|");
    e.tab(false);
    EXPECT_EQ(shown(e), "a |") << "до ступени";
    TextEdit block("a\n  b\nc");
    block.select(0, 5);  // a и b
    block.tab(false);
    EXPECT_EQ(block.text(), "  a\n    b\nc");
    EXPECT_EQ(block.selected(), "  a\n    b");
    block.tab(true);
    block.tab(true);
    EXPECT_EQ(block.text(), "a\nb\nc");
    TextEdit one = at_bar("    |x");
    one.tab(true);
    EXPECT_EQ(shown(one), "  |x") << "Shift+Tab без выделения — строка курсора";
}

TEST(TextEdit, BackspaceAndDelete) {
    TextEdit pair = at_bar("{|}");
    pair.backspace();
    EXPECT_EQ(shown(pair), "|") << "пустая пара — целиком";
    TextEdit indent = at_bar("{\n    |x");
    indent.backspace();
    EXPECT_EQ(shown(indent), "{\n  |x") << "в отступе — до прежней ступени";
    TextEdit utf = at_bar("эт|");
    utf.backspace();
    EXPECT_EQ(shown(utf), "э|");
    TextEdit word = at_bar("\"lifetime_ms|\"");
    word.backspace(true);
    EXPECT_EQ(shown(word), "\"|\"");
    TextEdit del = at_bar("|эт");
    del.erase();
    EXPECT_EQ(shown(del), "|т");
    del.erase(true);
    EXPECT_EQ(shown(del), "|");
    del.erase();
    EXPECT_EQ(del.text(), "") << "в конце — ничего";
    TextEdit sel("abc");
    sel.select(1, 3);
    sel.backspace();
    EXPECT_EQ(sel.text(), "a");
}

TEST(TextEdit, CutAndPaste) {
    TextEdit e("ключ: 40");
    e.select(0, e.text().find(':'));
    EXPECT_EQ(e.cut(), "ключ");
    EXPECT_EQ(e.text(), ": 40");
    EXPECT_TRUE(e.cut().empty()) << "без выделения — пусто";
    e.paste("a\r\nb\tc\x02");
    EXPECT_EQ(shown(e), "a\nb  c|: 40");
}

TEST(TextEdit, UndoRedoAndTypingRuns) {
    TextEdit e = at_bar("|");
    for (const char* c : {"a", "b", "c"})
        e.type(c);
    e.move(Motion::Left, false);
    e.type("x");
    EXPECT_EQ(e.text(), "abxc");
    EXPECT_TRUE(e.undo());
    EXPECT_EQ(shown(e), "ab|c");
    EXPECT_TRUE(e.undo());
    EXPECT_EQ(shown(e), "|") << "набор подряд — одной правкой";
    EXPECT_FALSE(e.undo());
    EXPECT_TRUE(e.redo());
    EXPECT_EQ(shown(e), "abc|");
    EXPECT_TRUE(e.redo());
    EXPECT_EQ(e.text(), "abxc");
    EXPECT_FALSE(e.redo());
    // Новая правка после отмены — повтора больше нет.
    (void)e.undo();
    e.type("y");
    EXPECT_FALSE(e.can_redo());
    // Выделение возвращается отменой.
    TextEdit sel("abc");
    sel.select(0, 2);
    sel.type("z");
    EXPECT_EQ(sel.text(), "zc");
    (void)sel.undo();
    EXPECT_EQ(sel.selected(), "ab");
    // История — не длиннее kMaxUndo.
    TextEdit many("");
    for (int i = 0; i < kMaxUndo + 10; ++i)
        many.enter();
    int undone = 0;
    while (many.undo())
        ++undone;
    EXPECT_EQ(undone, kMaxUndo);
}

TEST(TextEdit, ReplaceAllIsOneStepAndRevisionGrows) {
    TextEdit e("{\"a\":1}");
    const auto revision = e.revision();
    e.replace_all("{\n  \"a\": 1\n}\n", 4);
    EXPECT_GT(e.revision(), revision);
    EXPECT_EQ(e.caret(), 4U);
    EXPECT_TRUE(e.undo());
    EXPECT_EQ(e.text(), "{\"a\":1}");
    EXPECT_FALSE(e.can_undo());
    // Тот же текст — правки нет.
    e.replace_all("{\"a\":1}", 2);
    EXPECT_FALSE(e.can_undo());
    EXPECT_EQ(e.caret(), 2U);
    // reset — история пуста.
    e.type("x");
    e.reset("new");
    EXPECT_FALSE(e.can_undo());
    EXPECT_EQ(e.caret(), 0U);
}

TEST(TextEdit, RandomEditsKeepCaretValidAndUndoAll) {
    // Случайные правки и движения: курсор — в тексте и на начале знака
    // UTF-8; отмена всех — исходный текст, повтор всех — последний.
    const std::string start = "{\n  \"имя\": \"Разминка\",\n  \"stages\": [{}]\n}";
    TextEdit e(start);
    std::mt19937 rng(7);
    const auto pick = [&](std::size_t n) { return n == 0 ? 0 : rng() % n; };
    const std::array<const char*, 10> typed{"{", "}", "[", "]", "\"", "a", "я", " ", ",", ":"};
    const auto step = [&](int i) {
        switch (rng() % 12) {
            case 0: e.type(typed[pick(typed.size())]); break;
            case 1: e.enter(); break;
            case 2: e.tab((rng() & 1U) != 0); break;
            case 3: e.backspace((rng() & 1U) != 0); break;
            case 4: e.erase((rng() & 1U) != 0); break;
            case 5: e.paste("x\r\ny\tz"); break;
            case 6: (void)e.cut(); break;
            case 7: e.place(pick(e.text().size() + 1), (rng() & 1U) != 0); break;
            case 8: e.move(static_cast<Motion>(rng() % 12), (rng() & 1U) != 0, 3); break;
            case 9: e.select_word(pick(e.text().size() + 1)); break;
            case 10: (void)e.undo(); break;
            default: (void)e.redo(); break;
        }
        ASSERT_LE(e.caret(), e.text().size()) << i;
        ASSERT_LE(e.anchor(), e.text().size()) << i;
        if (e.caret() < e.text().size()) {
            ASSERT_NE(static_cast<unsigned char>(e.text()[e.caret()]) & 0xC0U, 0x80U) << i;
        }
    };
    // Правок меньше kMaxUndo — история цела.
    for (int i = 0; i < 200; ++i)
        step(i);
    const std::string last = e.text();
    while (e.undo()) {
    }
    EXPECT_EQ(e.text(), start);
    while (e.redo()) {
    }
    EXPECT_EQ(e.text(), last);
    for (int i = 200; i < 3000; ++i)
        step(i);
}

}  // namespace
}  // namespace aim::core
