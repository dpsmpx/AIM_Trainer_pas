// Файлы игрока — свой формат с версией (D-38): профиль profileN.ini со
// списком сценариев (D-65), aim_trainer.ini (D-30, D-33), имена файлов
// игрока для смены папки (D-35).

#include "core/profile_file.h"

#include <gtest/gtest.h>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "core/catalog.h"

namespace aim::core {
namespace {

// Список профиля без имён и этапов (D-97): номер, встроенный, «Хранить
// последних».
std::vector<std::tuple<int, std::optional<int>, int>> list_of(const std::vector<Scenario>& list) {
    std::vector<std::tuple<int, std::optional<int>, int>> out;
    out.reserve(list.size());
    for (const Scenario& s : list)
        out.emplace_back(s.id, s.builtin, s.keep);
    return out;
}

// Сценарий без постоянного номера (D-87): номер выдаёт список, а не
// встроенный сценарий сам по себе.
Scenario unnumbered(Scenario s) {
    s.id = 0;
    return s;
}

TEST(ProfileFile, WriteThenReadKeepsEverything) {
    Profile p;
    p.tutorial_seen = true;
    p.settings.average_runs = 100;
    p.settings.sound = false;
    p.settings.menu_effects = false;
    p.settings.theme = "моя тема";
    p.settings.hud = false;
    p.settings.replays = false;
    p.settings.font = 1;
    p.achievements[1] = true;
    p.achievements[7] = true;
    // Список игрока (D-65): «Классика» переименована и изменена, «Флик»
    // удалён, в конце — свой сценарий со всеми опциями.
    p.scenarios[1].name = "Разминка = 1";
    main_options(p.scenarios[1]).target_size = 32;
    p.scenarios.erase(p.scenarios.begin() + 4);
    p.scenarios.push_back({.name = "Мой замер",
                           .stages = {stage_of({.stimulus = Stimulus::Screen,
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
                                                .walking = false,
                                                .catch_trials = true,
                                                .cue = true,
                                                .choice = Buttons::Four})},
                           .builtin = {},
                           .adapt = {},
                           .about = {}});
    p.selected = 6;
    p.scenarios.back().keep = 0;
    number_scenarios(p.scenarios);
    ASSERT_EQ(p.scenarios.back().id, kPresetCount + 1) << "следующий после наибольшего";
    const std::string text = write_profile(p, "\r\n");
    EXPECT_TRUE(text.starts_with(kProfileVersionLine));
    EXPECT_NE(text.find("scenario.2.builtin=classic\r\n"), std::string::npos);
    EXPECT_NE(text.find("selected=7\r\n"), std::string::npos) << "номер в файле — с 1";
    // Имя и опции — в файле сценария (D-97): в профиле — только список.
    EXPECT_EQ(text.find("name="), std::string::npos);
    EXPECT_EQ(text.find("stimulus="), std::string::npos);
    const LoadedProfile loaded = read_profile(text);
    EXPECT_FALSE(loaded.corrupt);
    EXPECT_TRUE(loaded.reset_fields.empty());
    EXPECT_EQ(write_profile(loaded.profile, "\r\n"), text);
    EXPECT_EQ(list_of(loaded.profile.scenarios), list_of(p.scenarios));
    EXPECT_EQ(loaded.from_profile, std::vector<bool>(p.scenarios.size(), false));
    EXPECT_TRUE(loaded.profile.scenarios.back().name.empty()) << "имя — из файла сценария";
    EXPECT_EQ(loaded.profile.selected, 6);
    EXPECT_TRUE(loaded.profile.achievements[7]);
    EXPECT_FALSE(loaded.profile.achievements[0]);
    EXPECT_EQ(loaded.profile.settings.font, 1) << "Mono (D-43)";
    EXPECT_FALSE(loaded.profile.settings.hud);
    EXPECT_FALSE(loaded.profile.settings.replays);
}

TEST(ProfileFile, ScenarioNumbersAndReplayKeep) {
    // Постоянный номер сценария и «Хранить последних» (D-87, D-95): номер
    // — из файла, нет его или повтор — следующий после наибольшего;
    // последних — 0…100, иное — по умолчанию и в сброшенных.
    const std::string text =
        std::string(kProfileVersionLine) +
        "\nbuiltins=color,classic,dual,tracking,flick,peek,range,sound,"
        "doors,prefire,dash,wave,flank,strafe,vertical\nscenarios=4\nselected=1\n"
        "scenario.1.name=А\nscenario.1.id=7\nscenario.1.keep=0\n"
        "scenario.2.name=Б\nscenario.2.id=7\nscenario.2.keep=101\n"
        "scenario.3.name=В\nscenario.3.id=x\n"
        "scenario.4.name=Г\nscenario.4.id=3\nscenario.4.keep=100\n";
    const LoadedProfile loaded = read_profile(text);
    const std::vector<Scenario>& list = loaded.profile.scenarios;
    ASSERT_EQ(list.size(), 4U);
    EXPECT_EQ(list[0].id, 7);
    EXPECT_EQ(list[0].keep, 0);
    EXPECT_EQ(list[1].id, 8) << "повтор — следующий после наибольшего";
    EXPECT_EQ(list[1].keep, kDefaultReplayKeep);
    EXPECT_EQ(list[2].id, 9);
    EXPECT_EQ(list[3].id, 3);
    EXPECT_EQ(list[3].keep, kMaxReplayKeep);
    EXPECT_EQ(loaded.reset_fields, (std::vector<std::string>{"scenario.2.keep", "scenario.3.id"}));
    const std::string written = write_profile(loaded.profile, "\n");
    EXPECT_NE(written.find("scenario.2.id=8\nscenario.2.keep=20\n"), std::string::npos);
    EXPECT_EQ(list_of(read_profile(written).profile.scenarios), list_of(list));
    EXPECT_EQ(loaded.from_profile, std::vector<bool>(4, true)) << "имена — профиль прежней версии";
}

TEST(ProfileFile, EmptyListStaysEmpty) {
    Profile p;
    p.scenarios.clear();
    const LoadedProfile loaded = read_profile(write_profile(p, "\n"));
    EXPECT_TRUE(loaded.profile.scenarios.empty()) << "удалённые встроенные не возвращаются";
    EXPECT_EQ(loaded.profile.selected, 0);
    EXPECT_TRUE(loaded.reset_fields.empty());
}

TEST(ProfileFile, SoundBuiltinComesToOldProfiles) {
    // Профиль версии до звука (D-85): «Реакция на звук» — в конце списка.
    const std::string text = std::string(kProfileVersionLine) +
                             "\nbuiltins=color,classic,dual,tracking,flick,peek,range\n"
                             "scenarios=1\nselected=1\n"
                             "scenario.1.name=Классика\nscenario.1.builtin=classic\n";
    const LoadedProfile loaded = read_profile(text);
    const std::vector<Scenario>& list = loaded.profile.scenarios;
    ASSERT_EQ(list.size(), 9U) << "и «Два прохода», «Префайр», «Перебежка», «Волна», «Сбоку и "
                                  "сзади», «Стрейф», «Вертикаль» (D-66, D-67, D-103)";
    EXPECT_EQ(unnumbered(list.at(1)), builtin_scenario(7));
    EXPECT_EQ(list.at(1).name, "Реакция на звук");
    EXPECT_NE(write_profile(loaded.profile, "\n").find("builtin=sound"), std::string::npos);
}

TEST(ProfileFile, DoorsBuiltinComesToOldProfiles) {
    // Профиль до двух проходов (D-66): «Два прохода» — в конце списка.
    const std::string text = std::string(kProfileVersionLine) +
                             "\nbuiltins=color,classic,dual,tracking,flick,peek,range,sound\n"
                             "scenarios=1\nselected=1\n"
                             "scenario.1.name=Классика\nscenario.1.builtin=classic\n";
    const LoadedProfile loaded = read_profile(text);
    const std::vector<Scenario>& list = loaded.profile.scenarios;
    ASSERT_EQ(list.size(), 8U) << "и «Префайр» (D-67), «Перебежка» (D-66), «Волна», «Сбоку и "
                                  "сзади», «Стрейф», «Вертикаль» (D-103)";
    EXPECT_EQ(unnumbered(list.at(1)), builtin_scenario(8));
    EXPECT_EQ(list.at(1).name, "Два прохода");
    EXPECT_EQ(main_options(list.at(1)).arena, Arena::Doors);
    EXPECT_EQ(unnumbered(list.at(2)), builtin_scenario(9));
    EXPECT_TRUE(main_options(list.at(2)).prefire);
    EXPECT_EQ(unnumbered(list.at(3)), builtin_scenario(10));
    EXPECT_EQ(main_options(list.at(3)).dash, Dash::Run);
    EXPECT_EQ(unnumbered(list.at(4)), builtin_scenario(11));
    EXPECT_TRUE(main_options(list.at(4)).wave);
    EXPECT_EQ(unnumbered(list.at(5)), builtin_scenario(12));
    EXPECT_EQ(main_options(list.at(5)).arena, Arena::Ring);
    EXPECT_EQ(unnumbered(list.at(6)), builtin_scenario(13));
    EXPECT_EQ(main_options(list.at(6)).strafe, Strafe::Run);
    EXPECT_EQ(unnumbered(list.back()), builtin_scenario(14));
    EXPECT_EQ(main_options(list.back()).arena, Arena::Facade);
    const std::string written = write_profile(loaded.profile, "\n");
    EXPECT_NE(written.find("builtin=doors"), std::string::npos);
    EXPECT_NE(written.find("builtin=prefire"), std::string::npos);
    EXPECT_NE(written.find("builtin=dash"), std::string::npos);
    EXPECT_EQ(list_of(read_profile(written).profile.scenarios), list_of(list));
    EXPECT_EQ(loaded.from_profile,
              (std::vector<bool>{true, false, false, false, false, false, false, false}))
        << "новые встроенные — по набору, не из профиля";
}

TEST(ProfileFile, BuiltinsUnknownToWriterAreAppended) {
    // Файл программы, знавшей два встроенных: остальные — новые, в конец;
    // «Реакцию на цвет» игрок удалил — она не возвращается.
    const std::string text = std::string(kProfileVersionLine) +
                             "\nbuiltins=color,classic\nscenarios=1\nselected=1\n"
                             "scenario.1.name=Классика\nscenario.1.builtin=classic\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_TRUE(loaded.reset_fields.empty());
    const std::vector<Scenario>& list = loaded.profile.scenarios;
    ASSERT_EQ(static_cast<int>(list.size()), kPresetCount - 1);
    EXPECT_EQ(list[0].builtin, 1);
    EXPECT_EQ(main_options(list[0]), MeasureOptions{}) << "опции — из файла: тут их нет";
    for (int i = 2; i < kPresetCount; ++i)
        EXPECT_EQ(unnumbered(list.at(static_cast<std::size_t>(i - 1))), builtin_scenario(i));
}

TEST(ProfileFile, CatalogProgramKeepsItsWord) {
    // Программа каталога (D-105) — своим словом; в builtins её нет, и сама
    // в список она не идёт; имени нет — её имя.
    Profile p;
    ASSERT_TRUE(add_from_catalog(p.scenarios, kPresetCount + 1, false));
    const std::string written = write_profile(p, "\n");
    EXPECT_NE(written.find("builtin=flick_ramp\n"), std::string::npos);
    EXPECT_EQ(written.find("builtins=color,classic,dual,tracking,flick,peek,range,sound,doors,"
                           "prefire,dash,wave,flank,strafe,vertical\n"),
              written.find("builtins="))
        << "builtins — только встроенные";
    const LoadedProfile loaded = read_profile(written);
    EXPECT_EQ(list_of(loaded.profile.scenarios), list_of(p.scenarios));
    EXPECT_TRUE(loaded.reset_fields.empty());
    const std::string old = std::string(kProfileVersionLine) +
                            "\nbuiltins=color\nscenarios=2\nselected=1\n"
                            "scenario.1.name=\nscenario.1.builtin=warmup5\n"
                            "scenario.2.name=Своё\nscenario.2.builtin=nothing\n";
    const std::vector<Scenario> list = read_profile(old).profile.scenarios;
    ASSERT_EQ(static_cast<int>(list.size()), 2 + kPresetCount - 1) << "программ не прибавилось";
    EXPECT_EQ(list[0].builtin, kPresetCount);
    EXPECT_EQ(list[0].name, "Разминка 5 минут");
    EXPECT_EQ(list[1].builtin, std::nullopt);
}

TEST(ProfileFile, BadScenarioValuesAreReset) {
    const std::string text = std::string(kProfileVersionLine) +
                             "\nscenarios=3\nselected=9\n"
                             "scenario.1.name=\nscenario.1.builtin=flick\n"
                             "scenario.2.name=Мой\nscenario.2.builtin=laser\nscenario.2.size=500\n"
                             "scenario.2.stimulus=noise\nscenario.2.lives=7\n"
                             "scenario.4.name=Лишний\nscenario.0.name=Ноль\n";
    const LoadedProfile loaded = read_profile(text);
    const std::vector<Scenario>& list = loaded.profile.scenarios;
    ASSERT_EQ(list.size(), 2U) << "третьего нет, четвёртый — сверх числа";
    EXPECT_EQ(list[0].name, "Флик") << "пустое имя встроенного — его имя";
    EXPECT_EQ(list[1].name, "Мой");
    EXPECT_EQ(list[1].builtin, std::nullopt);
    EXPECT_EQ(main_options(list[1]).target_size, 40);
    EXPECT_EQ(main_options(list[1]).stimulus, Stimulus::Target);
    EXPECT_EQ(main_options(list[1]).lives, 7);
    EXPECT_EQ(loaded.profile.selected, 0);
    // selected, scenario.1.name, scenario.2.builtin, scenario.2.stimulus,
    // scenario.2 (размер вне границ), scenario.3 (нет).
    EXPECT_EQ(loaded.reset_fields.size(), 6U);
}

TEST(ProfileFile, ScenarioCountIsLimited) {
    const std::string base = std::string(kProfileVersionLine) + "\n";
    const LoadedProfile many = read_profile(base + "scenarios=500\n");
    EXPECT_TRUE(many.profile.scenarios.empty()) << "сценариев в файле нет";
    EXPECT_FALSE(many.reset_fields.empty());
    const LoadedProfile bad = read_profile(base + "scenarios=abc\n");
    EXPECT_EQ(bad.profile.scenarios, builtin_scenarios()) << "число не читается — как прежний";
}

// Профили прежних версий: общие настройки наборов — во встроенные,
// «Свой набор» — «Своим сценарием» (D-65).
TEST(ProfileFile, OldProfileMovesSettingsIntoBuiltins) {
    const std::string text = std::string(kProfileVersionLine) +
                             "\npreset=flick\ntarget_size=32\nlifetime_ms=1500\nlives=7\n"
                             "ending=time\ncustom.stimulus=target\ncustom.moving=1\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_TRUE(loaded.reset_fields.empty());
    const Profile& p = loaded.profile;
    const PresetSettings old{
        .target_size = 32, .lifetime_ms = 1500, .lives = 7, .ending = Ending::Time};
    ASSERT_EQ(p.scenarios.size(), builtin_scenarios().size() + 1);
    for (int i = 0; i < kPresetCount; ++i)
        EXPECT_EQ(unnumbered(p.scenarios.at(static_cast<std::size_t>(i))),
                  builtin_scenario(i, old));
    // Номера — по порядку (D-87): прежний профиль их не знал.
    for (int i = 0; i < static_cast<int>(p.scenarios.size()); ++i)
        EXPECT_EQ(p.scenarios.at(static_cast<std::size_t>(i)).id, i + 1);
    EXPECT_EQ(p.scenarios.back().name, kCustomScenarioName);
    EXPECT_EQ(p.scenarios.back().builtin, std::nullopt);
    EXPECT_TRUE(main_options(p.scenarios.back()).moving);
    EXPECT_EQ(p.selected, 4) << "«Флик» — тот же";
    // Записанный заново — уже списком: прежних ключей нет.
    const std::string again = write_profile(p, "\n");
    EXPECT_EQ(again.find("preset="), std::string::npos);
    EXPECT_EQ(again.find("custom."), std::string::npos);
    EXPECT_EQ(again.find("\ntarget_size="), std::string::npos);
}

TEST(ProfileFile, OldCustomRepeatingBuiltinIsNotAdded) {
    // «Свой набор» по умолчанию — те же параметры, что «Классика»: не
    // повторяется; выбран был он — выбрана «Классика».
    const LoadedProfile loaded =
        read_profile(std::string(kProfileVersionLine) + "\npreset=custom\n");
    EXPECT_EQ(loaded.profile.scenarios, builtin_scenarios());
    EXPECT_EQ(loaded.profile.selected, 1);
    EXPECT_TRUE(read_profile(std::string(kProfileVersionLine) + "\n").profile.scenarios ==
                builtin_scenarios());
}

TEST(ProfileFile, OldCustomItemAndItsBadValues) {
    // Номер 5 — «Свой набор» первых версий.
    const std::string text = std::string(kProfileVersionLine) +
                             "\npreset=5\ncustom.stimulus=laser\ncustom.buttons=color\n"
                             "custom.size=500\ncustom.lives=7\n";
    const LoadedProfile loaded = read_profile(text);
    const Profile& p = loaded.profile;
    ASSERT_EQ(p.scenarios.size(), builtin_scenarios().size() + 1);
    const MeasureOptions& c = main_options(p.scenarios.back());
    EXPECT_EQ(c.stimulus, Stimulus::Target) << "слово не то — по умолчанию";
    EXPECT_EQ(c.buttons, Buttons::Two);
    EXPECT_EQ(c.target_size, 40) << "вне границ — по умолчанию";
    EXPECT_EQ(c.lives, 7);
    EXPECT_EQ(p.selected, kPresetCount);
    EXPECT_EQ(loaded.reset_fields.size(), 2U) << "custom.stimulus и custom";
}

TEST(ProfileFile, OldPeekOptionsBadWordsAreDefault) {
    const std::string base = std::string(kProfileVersionLine) + "\n";
    const LoadedProfile old = read_profile(base + "preset=range\n");
    EXPECT_EQ(old.profile.selected, 6);
    const LoadedProfile bad =
        read_profile(base +
                     "custom.stimulus=peek\ncustom.lives=3\ncustom.arena=room\ncustom.range=close\n"
                     "custom.walking=2\n");
    ASSERT_EQ(bad.profile.scenarios.back().name, kCustomScenarioName);
    const MeasureOptions& c = main_options(bad.profile.scenarios.back());
    EXPECT_EQ(c.arena, Arena::Doorway);
    EXPECT_EQ(c.range, Range::Any);
    EXPECT_TRUE(c.walking);
    EXPECT_EQ(bad.reset_fields.size(), 3U);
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
    EXPECT_EQ(p.selected, Profile{}.selected);
    EXPECT_EQ(main_options(p.scenarios.at(1)).lives, 15);
    EXPECT_TRUE(p.settings.sound);
    EXPECT_EQ(main_options(p.scenarios.at(1)).target_size, 50);
    EXPECT_EQ(p.settings.theme, "neon") << "номер первых сборок — встроенная тема";
    EXPECT_TRUE(p.achievements[5]);
}

TEST(ProfileFile, SettingsOutOfRangeGoToDefault) {
    const std::string text =
        std::string(kProfileVersionLine) + "\nlifetime_ms=100\naverage_runs=9000\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_EQ(main_options(loaded.profile.scenarios.at(1)).lifetime_ms, 1000);
    EXPECT_EQ(loaded.profile.settings.average_runs, 50);
    EXPECT_EQ(loaded.reset_fields.size(), 2U) << "общие настройки наборов и свои";
}

TEST(ProfileFile, HealthSettingsRoundTripAndBounds) {
    Profile p;
    p.settings.health_series = 4;
    p.settings.health_survey = false;
    p.settings.birth_year = 1990;
    const Settings read = read_profile(write_profile(p, "\n")).profile.settings;
    EXPECT_EQ(read.health_series, 4);
    EXPECT_FALSE(read.health_survey);
    EXPECT_EQ(read.birth_year, 1990);
    EXPECT_EQ(read_profile(write_profile(Profile{}, "\n")).profile.settings.birth_year, 0)
        << "год рождения не указан — 0 (D-88)";
    // Вне границ — по умолчанию: серия с 1, год — 1900–2100, опрос — 0 или 1.
    const LoadedProfile bad = read_profile(std::string(kProfileVersionLine) +
                                           "\nhealth_series=0\nbirth_year=1800\nhealth_survey=2\n");
    EXPECT_EQ(bad.profile.settings.health_series, 1);
    EXPECT_EQ(bad.profile.settings.birth_year, 0);
    EXPECT_TRUE(bad.profile.settings.health_survey);
    EXPECT_EQ(bad.reset_fields, (std::vector<std::string>{"health_survey", "settings"}));
}

TEST(ProfileFile, ToleratesBomAndLineEndings) {
    const std::string text = "\xEF\xBB\xBF" + std::string(kProfileVersionLine) + "\r\npreset=0\r\n";
    const LoadedProfile loaded = read_profile(text);
    EXPECT_FALSE(loaded.corrupt);
    EXPECT_EQ(loaded.profile.selected, 0);
}

TEST(ProfileFile, NamesAndAppState) {
    EXPECT_EQ(profile_file_name(2), "profile2.ini");
    EXPECT_EQ(runs_file_name(3), "profile3_runs.csv");
    EXPECT_EQ(corrupt_backup_file_name(1), "profile1_corrupt_backup.txt");
    EXPECT_EQ(read_app_state(write_app_state({.last_profile = 3,
                                              .data_dir = {},
                                              .window = {},
                                              .language = {},
                                              .hardware = {},
                                              .hardware_selected = 0,
                                              .ai = {}},
                                             "\r\n"))
                  .last_profile,
              3);
    EXPECT_EQ(read_app_state("LastProfile=9\n").last_profile, 1);
    EXPECT_EQ(read_app_state("").last_profile, 1);
}

TEST(ProfileFile, AppStateKeepsChosenFolder) {
    // Путь с пробелами, кириллицей и «=» — как есть (D-33).
    const AppState state{.last_profile = 2,
                         .data_dir = "D:\\Мои игры\\a=b\\",
                         .window = {},
                         .language = {},
                         .hardware = {},
                         .hardware_selected = 0,
                         .ai = {}};
    const AppState read = read_app_state(write_app_state(state, "\r\n"));
    EXPECT_EQ(read.last_profile, 2);
    EXPECT_EQ(read.data_dir, state.data_dir);
    EXPECT_EQ(write_app_state({.last_profile = 1,
                               .data_dir = {},
                               .window = {},
                               .language = {},
                               .hardware = {},
                               .hardware_selected = 0,
                               .ai = {}},
                              "\n"),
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
                         .language = {},
                         .hardware = {},
                         .hardware_selected = 0,
                         .ai = {}};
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

TEST(ProfileFile, KeepsAdaptationSteps) {
    // Ступени «Усложнять» (D-100) — в профиле, по номеру сценария и этапа,
    // с ключом правила; без ступеней — строк нет.
    Profile p;
    EXPECT_EQ(write_profile(p, "\n").find(".adapt."), std::string::npos);
    set_adapt_state(p.scenarios.front(), 1,
                    {.step = 3, .streak = 1, .best = 4, .rule = "lifetime_ms:1000:400:4"});
    const std::string text = write_profile(p, "\n");
    EXPECT_NE(text.find("scenario.1.adapt.2=3,1,4,lifetime_ms:1000:400:4\n"), std::string::npos)
        << text;
    EXPECT_EQ(text.find("scenario.1.adapt.1="), std::string::npos);
    const Profile back = read_profile(text).profile;
    ASSERT_EQ(back.scenarios.front().adapt.size(), 2U);
    EXPECT_EQ(back.scenarios.front().adapt[1], p.scenarios.front().adapt[1]);
    // Вне смысла — без ступени.
    std::string odd = text;
    odd.replace(odd.find("3,1,4,"), 6, "x,1,4,");
    EXPECT_TRUE(read_profile(odd).profile.scenarios.front().adapt.empty());
    std::string short_line = text;
    short_line.replace(short_line.find(",lifetime_ms:1000:400:4"), 23, "");
    EXPECT_TRUE(read_profile(short_line).profile.scenarios.front().adapt.empty());
}

TEST(ProfileFile, AppStateKeepsAi) {
    // Нейросеть (D-98) — у компьютера, в aim_trainer.ini; не трогали — строк
    // нет; ключа в файле нет никогда — он в системном хранилище.
    EXPECT_EQ(write_app_state(AppState{}, "\n").find("Ai"), std::string::npos);
    AppState state;
    state.ai.provider = Provider::Custom;
    state.ai.models.at(static_cast<std::size_t>(Provider::Custom)) = "qwen3:8b";
    state.ai.models.at(static_cast<std::size_t>(Provider::OpenAI)) = "gpt-6-luna";
    state.ai.url = "http://localhost:11434/v1";
    state.ai.requests_per_day = 45;
    state.ai.usage = {.day = {.year = 2026, .month = 10, .day = 24},
                      .requests = 7,
                      .tokens_day = 12'345,
                      .tokens_total = 9'876'543'210LL};
    state.ai.ffmpeg = "C:\\Программы\\ffmpeg\\bin\\ffmpeg.exe";
    const std::string text = write_app_state(state, "\r\n");
    EXPECT_NE(text.find("AiProvider=custom\r\n"), std::string::npos) << text;
    EXPECT_NE(text.find("AiModel.custom=qwen3:8b\r\n"), std::string::npos);
    EXPECT_NE(text.find("AiModel.openai=gpt-6-luna\r\n"), std::string::npos);
    EXPECT_EQ(text.find("AiModel.anthropic"), std::string::npos);
    EXPECT_NE(text.find("AiDay=2026-10-24\r\n"), std::string::npos);
    EXPECT_NE(text.find("AiTokensTotal=9876543210\r\n"), std::string::npos);
    EXPECT_EQ(text.find("Key"), std::string::npos);
    EXPECT_NE(text.find("AiFfmpeg=C:\\Программы\\ffmpeg\\bin\\ffmpeg.exe\r\n"), std::string::npos);
    EXPECT_EQ(read_app_state(text), state);
    // Вне смысла — по умолчанию.
    const AppState odd = read_app_state(
        "AiProvider=claude\nAiModel.openai=two words\nAiModel.nobody=x\nAiUrl=a b\n"
        "AiRequestsPerDay=0\nAiDay=2026-13-40\nAiRequests=-3\nAiTokensDay=x\n"
        "AiTokensTotal=-1\nAiFfmpeg=\nAiFfmpeg= ffmpeg\n");
    EXPECT_EQ(odd.ai, AiSettings{});
}

TEST(ProfileFile, AppStateKeepsHardwareSets) {
    // Наборы оборудования (D-89) — у компьютера, в aim_trainer.ini.
    AppState state;
    state.hardware = {{.name = "Монитор + мышь",
                       .monitor_ms = 6.5,
                       .mouse_ms = 2.0,
                       .method = HardwareMethod::Numbers,
                       .date = {.year = 2026, .month = 10, .day = 20}},
                      {.name = "Ноутбук",
                       .monitor_ms = 0.0,
                       .mouse_ms = 1.5,
                       .method = HardwareMethod::Numbers,
                       .date = {.year = 2026, .month = 10, .day = 21}}};
    state.hardware_selected = 2;
    const std::string text = write_app_state(state, "\r\n");
    EXPECT_NE(text.find("Hardware.1.Name=Монитор + мышь\r\n"), std::string::npos) << text;
    EXPECT_NE(text.find("Hardware.2.Date=2026-10-21\r\n"), std::string::npos);
    EXPECT_NE(text.find("HardwareSelected=2\r\n"), std::string::npos);
    EXPECT_EQ(read_app_state(text), state);
    // Без имени — не набор, номер выбранного — за набором; поправки — в
    // границах на шаге; выбранный вне списка — без поправки.
    const AppState odd = read_app_state(
        "Hardware.1.MonitorMs=5\nHardware.3.Name=Мой\nHardware.3.MonitorMs=999\n"
        "Hardware.3.MouseMs=1.26\nHardware.3.Date=2026-13-01\nHardware.9.Name=Лишний\n"
        "HardwareSelected=3\n");
    ASSERT_EQ(odd.hardware.size(), 1U);
    EXPECT_EQ(odd.hardware[0].name, "Мой");
    EXPECT_DOUBLE_EQ(odd.hardware[0].monitor_ms, kMaxMonitorMs);
    EXPECT_DOUBLE_EQ(odd.hardware[0].mouse_ms, 1.5);
    EXPECT_EQ(odd.hardware[0].date, LocalTime{}) << "дата вне смысла — по умолчанию";
    EXPECT_EQ(odd.hardware_selected, 1);
    EXPECT_EQ(read_app_state("Hardware.1.Name=A\nHardwareSelected=4\n").hardware_selected, 0);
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
