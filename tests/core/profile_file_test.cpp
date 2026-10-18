// Файлы игрока — свой формат с версией (D-38): профиль profileN.ini,
// aim_trainer.ini (D-30, D-33), имена файлов игрока для смены папки (D-35).

#include "core/profile_file.h"

#include <gtest/gtest.h>

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace aim::core {
namespace {

TEST(ProfileFile, WriteThenReadKeepsEverything) {
    Profile p;
    p.preset = 4;
    p.tutorial_seen = true;
    p.settings.preset = {
        .target_size = 32, .lifetime_ms = 1500, .lives = 7, .ending = Ending::Time};
    p.settings.average_runs = 100;
    p.settings.sound = false;
    p.settings.menu_effects = false;
    p.settings.theme = "моя тема";
    p.settings.hud = false;
    p.settings.replays = false;
    p.settings.font = 1;
    p.achievements[1] = true;
    p.achievements[7] = true;
    p.custom = {.stimulus = Stimulus::Screen,
                .action = Action::Hover,
                .buttons = Buttons::Four,
                .moving = true,
                .grows = false,
                .bombs = false,
                .target_size = 22,
                .lifetime_ms = 4200,
                .ending = Ending::Time,
                .lives = 3,
                .duration_s = 120,
                .targets = 4,
                .speedup = true,
                .arena = Arena::Yard,
                .range = Range::Far,
                .walking = false};
    const std::string text = write_profile(p, "\r\n");
    EXPECT_TRUE(text.starts_with(kProfileVersionLine));
    const LoadedProfile loaded = read_profile(text);
    EXPECT_FALSE(loaded.corrupt);
    EXPECT_TRUE(loaded.reset_fields.empty());
    EXPECT_EQ(write_profile(loaded.profile, "\r\n"), text);
    EXPECT_EQ(loaded.profile.preset, 4);
    EXPECT_EQ(loaded.profile.settings.preset.ending, Ending::Time);
    EXPECT_TRUE(loaded.profile.achievements[7]);
    EXPECT_FALSE(loaded.profile.achievements[0]);
    EXPECT_EQ(loaded.profile.custom, p.custom) << "«Свой набор» — как оставлен, даже не к замеру";
    EXPECT_EQ(loaded.profile.settings.font, 1) << "Mono (D-43)";
    EXPECT_FALSE(loaded.profile.settings.hud);
    EXPECT_FALSE(loaded.profile.settings.replays);
}

TEST(ProfileFile, FontWordOrDefault) {
    const std::string base = std::string(kProfileVersionLine) + "\n";
    EXPECT_EQ(read_profile(base + "font=mono\n").profile.settings.font, 1);
    const LoadedProfile odd = read_profile(base + "font=comic\n");
    EXPECT_EQ(odd.profile.settings.font, 0) << "не то слово — Condensed";
    EXPECT_EQ(odd.reset_fields.size(), 1U);
    EXPECT_NE(write_profile(Profile{}, "\n").find("font=condensed"), std::string::npos);
}

TEST(ProfileFile, ThemeNameWithPathOrControlCharsIsReset) {
    // Имя темы — имя файла themes/ИМЯ.ini (D-44); найдено фаззингом:
    // «\r» перед переводом строки оставался в имени, и тема не находилась.
    const std::array<std::string_view, 4> bads{"a/b", "..\\x", "про\tба",
                                               std::string_view("x\0y", 3)};
    for (const std::string_view bad : bads) {
        const std::string text =
            std::string(kProfileVersionLine) + "\ntheme=" + std::string(bad) + "\n";
        const LoadedProfile loaded = read_profile(text);
        EXPECT_EQ(loaded.profile.settings.theme, "dark") << bad;
        EXPECT_EQ(loaded.reset_fields, std::vector<std::string>{"theme"}) << bad;
    }
    const LoadedProfile ok = read_profile(std::string(kProfileVersionLine) + "\ntheme=проба\n");
    EXPECT_EQ(ok.profile.settings.theme, "проба");
    EXPECT_TRUE(ok.reset_fields.empty());
}

TEST(ProfileFile, CustomItemAndItsBadValues) {
    const std::string text = std::string(kProfileVersionLine) +
                             "\npreset=5\ncustom.stimulus=laser\ncustom.buttons=color\n"
                             "custom.size=500\ncustom.lives=7\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_EQ(loaded.profile.preset, kCustomItem);
    EXPECT_EQ(loaded.profile.custom.stimulus, Stimulus::Target) << "слово не то — по умолчанию";
    EXPECT_EQ(loaded.profile.custom.buttons, Buttons::Two);
    EXPECT_EQ(loaded.profile.custom.target_size, 40) << "вне границ — по умолчанию";
    EXPECT_EQ(loaded.profile.custom.lives, 7);
    EXPECT_EQ(loaded.reset_fields.size(), 2U) << "custom.stimulus и custom";
}

TEST(ProfileFile, PeekOptionsAndRangeItem) {
    // Опции 3D «Своего набора» и пункт «Дальность» — словами (D-61); в
    // прежнем профиле их нет — по умолчанию; не то слово — по умолчанию.
    Profile p;
    p.preset = 6;
    const std::string text = write_profile(p, "\n");
    EXPECT_NE(text.find("preset=range"), std::string::npos);
    EXPECT_NE(text.find("custom.arena=doorway"), std::string::npos);
    EXPECT_NE(text.find("custom.range=any"), std::string::npos);
    EXPECT_NE(text.find("custom.walking=1"), std::string::npos);
    EXPECT_EQ(read_profile(text).profile.preset, 6);
    const std::string base = std::string(kProfileVersionLine) + "\n";
    const LoadedProfile old = read_profile(base + "preset=peek\n");
    EXPECT_EQ(old.profile.custom.arena, Arena::Doorway);
    EXPECT_TRUE(old.profile.custom.walking);
    const LoadedProfile bad =
        read_profile(base + "custom.arena=room\ncustom.range=close\ncustom.walking=2\n");
    EXPECT_EQ(bad.profile.custom.arena, Arena::Doorway);
    EXPECT_EQ(bad.profile.custom.range, Range::Any);
    EXPECT_TRUE(bad.profile.custom.walking);
    EXPECT_FALSE(bad.reset_fields.empty());
}

TEST(ProfileFile, ForeignFileIsCorrupt) {
    // Профиль Pascal-версии и прежний формат — не этой программы (D-38).
    EXPECT_TRUE(read_profile("[Stats]\nBestScore=10\n").corrupt);
    EXPECT_TRUE(read_profile("").corrupt);
    EXPECT_TRUE(read_profile("# DP AIM Trainer profile v2\npreset=1\n").corrupt);
}

TEST(ProfileFile, BadValuesResetOthersKept) {
    const std::string text = std::string(kProfileVersionLine) +
                             "\npreset=9\nlives=abc\nsound=2\ntarget_size=50\n"
                             "theme=1\nachievement.sniper=1\nunknown_key=5\nno equals sign\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_FALSE(loaded.corrupt);
    EXPECT_EQ(loaded.reset_fields.size(), 3U) << "preset, lives, sound";
    const Profile& p = loaded.profile;
    EXPECT_EQ(p.preset, Profile{}.preset);
    EXPECT_EQ(p.settings.preset.lives, 15);
    EXPECT_TRUE(p.settings.sound);
    EXPECT_EQ(p.settings.preset.target_size, 50);
    EXPECT_EQ(p.settings.theme, "neon") << "номер первых сборок — встроенная тема";
    EXPECT_TRUE(p.achievements[5]);
}

TEST(ProfileFile, SettingsOutOfRangeGoToDefault) {
    const std::string text =
        std::string(kProfileVersionLine) + "\nlifetime_ms=100\naverage_runs=9000\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_EQ(loaded.profile.settings.preset.lifetime_ms, 1000);
    EXPECT_EQ(loaded.profile.settings.average_runs, 50);
    EXPECT_EQ(loaded.reset_fields.size(), 1U);
}

TEST(ProfileFile, ToleratesBomAndLineEndings) {
    const std::string text = "\xEF\xBB\xBF" + std::string(kProfileVersionLine) + "\r\npreset=0\r\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_FALSE(loaded.corrupt);
    EXPECT_EQ(loaded.profile.preset, 0);
}

TEST(ProfileFile, NamesAndAppState) {
    EXPECT_EQ(profile_file_name(2), "profile2.ini");
    EXPECT_EQ(runs_file_name(3), "profile3_runs.csv");
    EXPECT_EQ(corrupt_backup_file_name(1), "profile1_corrupt_backup.txt");
    EXPECT_EQ(read_app_state(
                  write_app_state({.last_profile = 3, .data_dir = {}, .window = {}, .language = {}},
                                  "\r\n"))
                  .last_profile,
              3);
    EXPECT_EQ(read_app_state("LastProfile=9\n").last_profile, 1);
    EXPECT_EQ(read_app_state("").last_profile, 1);
}

TEST(ProfileFile, AppStateKeepsChosenFolder) {
    // Путь с пробелами, кириллицей и «=» — как есть (D-33).
    const AppState state{
        .last_profile = 2, .data_dir = "D:\\Мои игры\\a=b\\", .window = {}, .language = {}};
    const AppState read = read_app_state(write_app_state(state, "\r\n"));
    EXPECT_EQ(read.last_profile, 2);
    EXPECT_EQ(read.data_dir, state.data_dir);
    EXPECT_EQ(
        write_app_state({.last_profile = 1, .data_dir = {}, .window = {}, .language = {}}, "\n"),
        "[App]\nLastProfile=1\n")
        << "без выбранной папки — без строки DataDir";
}

TEST(ProfileFile, AppStateKeepsWindow) {
    // Окно при закрытии (D-53): место может быть левее и выше главного монитора.
    const AppState state{.last_profile = 2,
                         .data_dir = {},
                         .window = WindowState{.window = {.x = -1500, .y = 40, .w = 1280, .h = 720},
                                               .maximized = false,
                                               .fullscreen = true},
                         .language = {}};
    EXPECT_EQ(read_app_state(write_app_state(state, "\r\n")), state);
    // Без одного из чисел, с нулевым или огромным размером — окна нет.
    EXPECT_FALSE(read_app_state("WindowX=1\nWindowY=2\nWindowWidth=800\n").window);
    EXPECT_FALSE(read_app_state("WindowX=1\nWindowY=2\nWindowWidth=0\nWindowHeight=600\n").window);
    EXPECT_FALSE(
        read_app_state("WindowX=1\nWindowY=2\nWindowWidth=800\nWindowHeight=9999999\n").window);
    EXPECT_FALSE(
        read_app_state("WindowX=abc\nWindowY=2\nWindowWidth=800\nWindowHeight=600\n").window);
    const AppState plain =
        read_app_state("LastProfile=3\nWindowX=5\nWindowY=6\nWindowWidth=900\nWindowHeight=700\n");
    ASSERT_TRUE(plain.window);
    const WindowState w = plain.window.value_or(WindowState{});
    EXPECT_EQ(w.window, (Area{.x = 5, .y = 6, .w = 900, .h = 700}));
    EXPECT_FALSE(w.maximized);
    EXPECT_FALSE(w.fullscreen);
    EXPECT_EQ(plain.last_profile, 3);
}

TEST(ProfileFile, AppStateKeepsLanguage) {
    // Язык — один на все профили (D-54); не записан или не тот — пусто.
    EXPECT_EQ(read_app_state("Language=en\n").language, Lang::En);
    EXPECT_EQ(read_app_state("Language=ru\n").language, Lang::Ru);
    EXPECT_EQ(read_app_state("Language=fr\n").language, std::nullopt);
    EXPECT_EQ(read_app_state("").language, std::nullopt);
    AppState state;
    state.language = Lang::En;
    EXPECT_EQ(read_app_state(write_app_state(state, "\r\n")), state);
}

TEST(ProfileFile, PlayerFilesForFolderChange) {
    for (const char* name : {"profile1.ini", "profile4_runs.csv", "profile2_corrupt_backup.txt",
                             "export_profile3_20261016.csv"})
        EXPECT_TRUE(is_player_file(name)) << name;
    for (const char* name :
         {"aim_trainer.ini", "profile.ini", "profile1.ini.tmp", "profile1_stats.ini",
          "export_profile1_2026.csv", "export_profile_20261016.csv", "notes.txt"})
        EXPECT_FALSE(is_player_file(name)) << name;
}

TEST(ProfileFile, BackupFolderNameHasMinuteAndAttempt) {
    const LocalTime when{.year = 2026, .month = 10, .day = 6, .hour = 9, .minute = 5};
    EXPECT_EQ(backup_folder_name(when, 1), "backup_20261006_0905");
    EXPECT_EQ(backup_folder_name(when, 2), "backup_20261006_0905_2");
    EXPECT_FALSE(is_player_file(backup_folder_name(when, 1))) << "папка копий не копируется";
}

}  // namespace
}  // namespace aim::core
