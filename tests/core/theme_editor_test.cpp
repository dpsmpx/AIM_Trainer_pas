// Редактор темы без окна (D-51): выбор роли с прокруткой, каналы цвета в
// границах, «Как в основе», имя новой темы и файл, который он пишет.

#include "core/theme_editor.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "core/layout.h"
#include "core/theme.h"

namespace aim::core {
namespace {

const Theme& dark() {
    return kThemes.front().theme;
}

const Theme& neon() {
    return builtin_theme("neon")->theme;
}

TEST(ThemeEditor, OpensOnFirstRoleUnchanged) {
    ThemeEditor e;
    e.open(dark(), "dark", "Своя 1", true);
    EXPECT_EQ(e.selected(), 0);
    EXPECT_EQ(e.scroll(), 0);
    EXPECT_FALSE(e.changed());
    EXPECT_TRUE(e.new_file());
    EXPECT_EQ(e.name(), "Своя 1");
    EXPECT_EQ(e.key().key, "background");
    EXPECT_EQ(e.color(), dark().background);
}

TEST(ThemeEditor, SelectionStaysVisibleAndInBounds) {
    ThemeEditor e;
    e.open(dark(), "dark", "x", false);
    e.select(20);
    EXPECT_EQ(e.scroll(), 20 - kEditorRows + 1) << "выбранная — последняя видимая";
    e.select(3);
    EXPECT_EQ(e.scroll(), 3) << "выбранная — первая видимая";
    e.select(-5);
    EXPECT_EQ(e.selected(), 0);
    e.select(1'000);
    EXPECT_EQ(e.selected(), kThemeRoles - 1);
    EXPECT_EQ(e.scroll(), kEditorMaxScroll);
    e.scroll_by(-100);
    EXPECT_EQ(e.scroll(), 0);
    EXPECT_EQ(e.selected(), kThemeRoles - 1) << "прокрутка выбор не меняет";
    e.scroll_by(100);
    EXPECT_EQ(e.scroll(), kEditorMaxScroll);
}

TEST(ThemeEditor, ChannelsChangeOnlySelectedRoleWithinBounds) {
    ThemeEditor e;
    e.open(dark(), "dark", "x", false);
    e.select(1);  // accent
    e.set_channel(0, 300);
    e.set_channel(1, 7);
    e.set_channel(2, -4);
    e.set_channel(3, 128);
    EXPECT_EQ(e.theme().accent, (Rgba{255, 7, 0, 128}));
    EXPECT_EQ(e.channel(0), 255);
    EXPECT_EQ(e.channel(3), 128);
    EXPECT_TRUE(e.changed());
    Theme expected = dark();
    expected.accent = e.theme().accent;
    EXPECT_EQ(e.theme(), expected) << "остальные роли — как были";
}

TEST(ThemeEditor, ResetRoleTakesBaseColorAlsoForPresetButtons) {
    Theme mine = neon();
    mine.presets.at(2) = {1, 2, 3, 4};
    mine.panel = {5, 6, 7, 8};
    ThemeEditor e;
    e.open(mine, "neon", "моя", false);
    // preset_dual — цвет в массиве presets.
    const auto dual = std::find_if(kThemeKeys.begin(), kThemeKeys.end(),
                                   [](const ThemeKey& k) { return k.key == "preset_dual"; });
    e.select(static_cast<int>(dual - kThemeKeys.begin()));
    ASSERT_EQ(e.key().key, "preset_dual");
    e.reset_role();
    EXPECT_EQ(e.theme().presets.at(2), neon().presets.at(2));
    EXPECT_EQ(e.theme().panel, (Rgba{5, 6, 7, 8})) << "другие роли не тронуты";
    EXPECT_TRUE(e.changed());
}

TEST(ThemeEditor, EditorFileReadsBackWithBase) {
    Theme t = neon();
    t.accent = {1, 2, 3, 4};
    const std::string text = write_theme_file(t, "neon", "\r\n");
    const ParsedTheme back = read_theme(text);
    EXPECT_EQ(back.bad_lines, 0);
    EXPECT_EQ(back.base, "neon");
    EXPECT_EQ(back.theme, t);
    EXPECT_TRUE(text.starts_with(";")) << "заголовок — пояснением";
    EXPECT_EQ(read_theme("").base, "dark");
    EXPECT_EQ(read_theme("base=sepia\n").base, "dark") << "неверная основа — тёмная";
}

TEST(ThemeEditor, FreeNameIsFirstMissingNumber) {
    EXPECT_EQ(free_theme_name({}), "Своя 1");
    EXPECT_EQ(free_theme_name({"Своя 1", "Своя 2"}), "Своя 3");
    EXPECT_EQ(free_theme_name({"Своя 2", "моя"}), "Своя 1");
}

}  // namespace
}  // namespace aim::core
