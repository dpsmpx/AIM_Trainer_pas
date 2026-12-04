// Файлы игрока программы (D-11, D-30): новый профиль сразу записан, как у
// образца; повреждённый — копия и умолчания; последний профиль запоминается
// (AUD-21); у истории один заголовок; экспорт и смена папки сохранений
// (D-33, D-35); реплеи в replays/ (D-39). Каталоги — временные в текущем.

#include "app/player_files.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/catalog.h"
#include "core/health_file.h"
#include "core/menu.h"
#include "core/profile_file.h"
#include "core/replay.h"
#include "core/runs.h"
#include "core/scenario_file.h"
#include "core/studio.h"
#include "core/text.h"
#include "platform/key_store.h"

namespace aim::app {
namespace {

// Каталог у каждого теста свой: CTest запускает их параллельно.
std::string test_dir() {
    return std::string("player_files_test_") +
           ::testing::UnitTest::GetInstance()->current_test_info()->name() + "/";
}

// «Классика» и «Флик» — предустановленные (D-109): реплеи — в каталоге
// preset_<слово>.
const int kClassic = core::preset_id(1);
const int kFlick = core::preset_id(4);
constexpr std::string_view kClassicDir = "scenarios/profile1/preset_classic/";

// Время смены папки — для имени backup_… (D-35).
constexpr core::LocalTime kWhen{.year = 2026, .month = 10, .day = 16, .hour = 15, .minute = 32};

class PlayerFilesTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::filesystem::remove_all(dir_);
        ASSERT_TRUE(SDL_CreateDirectory(dir_.c_str()));
    }
    void TearDown() override { std::filesystem::remove_all(dir_); }

    [[nodiscard]] PlayerFiles files() const { return PlayerFiles(platform::Storage(dir_)); }

    std::string dir_ = test_dir();
    platform::Storage disk_{dir_};
    std::vector<std::string> messages_;
    std::string error_;
};

TEST_F(PlayerFilesTest, NewProfileIsWrittenWithDefaults) {
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    EXPECT_TRUE(messages_.empty());
    EXPECT_EQ(f.profile_number(), 1);
    EXPECT_EQ(disk_.read("profile1.ini"), core::write_profile(core::Profile{}, platform::kNewline));
    EXPECT_TRUE(p.runs.empty());
    EXPECT_FALSE(disk_.exists("profile1_runs.csv")) << "история — с первым замером";
}

TEST_F(PlayerFilesTest, SavedProfileIsReadBack) {
    core::Profile p;
    p.selected = 2;
    p.settings.theme = "minimal";
    {
        PlayerFiles f = files();
        f.load(messages_);
        ASSERT_TRUE(f.save(p, error_)) << error_;
    }
    PlayerFiles again = files();
    const core::Profile read = again.load(messages_);
    EXPECT_TRUE(messages_.empty());
    EXPECT_EQ(read.selected, 2);
    EXPECT_EQ(read.settings.theme, "minimal");
}

TEST_F(PlayerFilesTest, ForeignProfileIsCopiedAndReset) {
    const std::string foreign = "[Stats]\nBestScore=10\nGamesPlayed=7\n";
    ASSERT_TRUE(disk_.write("profile1.ini", foreign, error_)) << error_;
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    EXPECT_EQ(p.selected, core::Profile{}.selected);
    EXPECT_EQ(messages_.size(), 1U);
    EXPECT_EQ(disk_.read("profile1_corrupt_backup.txt"), foreign);
    EXPECT_EQ(disk_.read("profile1.ini"), core::write_profile(core::Profile{}, platform::kNewline));
}

TEST_F(PlayerFilesTest, OutOfRangeValueIsResetAndWritten) {
    core::Profile p;
    p.selected = 2;
    std::string text = core::write_profile(p, platform::kNewline);
    text += std::format("preset.classic.keep=999{}", platform::kNewline);
    ASSERT_TRUE(disk_.write("profile1.ini", text, error_)) << error_;

    PlayerFiles f = files();
    const core::Profile read = f.load(messages_);
    EXPECT_EQ(messages_.size(), 1U);
    EXPECT_EQ(read.selected, 2);
    EXPECT_EQ(core::find_scenario(read, kClassic)->keep, core::kDefaultReplayKeep);
    EXPECT_EQ(disk_.read("profile1.ini"), core::write_profile(read, platform::kNewline));
}

TEST_F(PlayerFilesTest, ScenarioFilesHoldNamesAndStages) {
    // Имя и этапы своего — кодом в файле сценария его каталога (D-97,
    // D-111): записаны
    // с профилем, правка — в файл, вне границ — сброшено и записано; у
    // предустановленных файлов нет (D-109).
    const std::string file = "scenarios/profile1/1/scenario.dpaim";
    {
        PlayerFiles f = files();
        core::Profile p = f.load(messages_);
        EXPECT_TRUE(messages_.empty());
        EXPECT_FALSE(disk_.exists("scenarios")) << "своих нет — и файлов нет";
        ASSERT_EQ(core::copy_preset(p, 1), 1);
        ASSERT_TRUE(f.save(p, error_)) << error_;
        ASSERT_TRUE(disk_.exists(file));
        const core::Scenario& own = p.scenarios.at(0);
        EXPECT_EQ(disk_.read(file),
                  core::write_scenario_code(own.name, own.stages, own.about, platform::kNewline));
        EXPECT_FALSE(disk_.exists(std::string(kClassicDir) + "scenario.dpaim"));
        p.scenarios.at(0).name = "Разминка";
        core::Stage second = core::stage_of(core::preset_options(0, {}));
        second.pass_reaction_ms = 300;
        p.scenarios.at(0).stages.push_back(second);
        ASSERT_TRUE(f.save(p, error_)) << error_;
        EXPECT_EQ(disk_.read("profile1.ini"), core::write_profile(p, platform::kNewline));
    }
    PlayerFiles f = files();
    core::Profile read = f.load(messages_);
    EXPECT_TRUE(messages_.empty()) << messages_.front();
    EXPECT_EQ(read.scenarios.at(0).name, "Разминка");
    ASSERT_EQ(read.scenarios.at(0).stages.size(), 2U);
    EXPECT_EQ(read.scenarios.at(0).stages[1].pass_reaction_ms, 300);
    // Значение вне границ в файле сценария — сброшено, файл переписан.
    std::string text = disk_.read(file).value_or("");
    text.replace(text.find("\"reaction_ms\": 300"), 18, "\"reaction_ms\": 5");
    ASSERT_TRUE(disk_.write(file, text, error_)) << error_;
    messages_.clear();
    read = files().load(messages_);
    ASSERT_EQ(messages_.size(), 1U);
    EXPECT_NE(messages_[0].find("Разминка"), std::string::npos) << messages_[0];
    EXPECT_EQ(read.scenarios.at(0).stages[1].pass_reaction_ms, 0);
    EXPECT_EQ(disk_.read(file),
              core::write_scenario_code("Разминка", read.scenarios.at(0).stages,
                                        read.scenarios.at(0).about, platform::kNewline));
}

TEST_F(PlayerFilesTest, MissingOrBrokenScenarioFiles) {
    // Своего сценария без файла нет — убран из списка и откреплён (D-109);
    // испорченный файл — копия и «Классика» (D-97).
    core::Profile p;
    {
        PlayerFiles f = files();
        p = f.load(messages_);
        for (const int entry : {0, 1, 4})
            core::pin(p, core::copy_preset(p, entry));
        p.selected = 4;  // копия «Классики»
        ASSERT_TRUE(f.save(p, error_)) << error_;
    }
    ASSERT_TRUE(disk_.remove("scenarios/profile1/2/scenario.dpaim", error_));
    ASSERT_TRUE(disk_.write("scenarios/profile1/3/scenario.dpaim", "мусор", error_));
    core::Profile read = files().load(messages_);
    ASSERT_EQ(messages_.size(), 2U);
    ASSERT_EQ(read.scenarios.size(), 2U) << "своего без файла нет";
    EXPECT_FALSE(core::is_pinned(read, 2));
    EXPECT_EQ(read.pinned.at(static_cast<std::size_t>(read.selected)), 3)
        << "открепился выбранный — следующий";
    EXPECT_EQ(read.scenarios.at(0), p.scenarios.at(0));
    EXPECT_EQ(read.scenarios.at(1).stages, core::builtin_scenario(1).stages) << "испорченный";
    EXPECT_EQ(read.scenarios.at(1).name, core::kCustomScenarioName);
    EXPECT_EQ(disk_.read("scenarios/profile1/3/scenario_corrupt_backup.txt"), "мусор");
    EXPECT_NE(disk_.read("scenarios/profile1/3/scenario.dpaim"), "мусор") << "записан заново";
    EXPECT_EQ(disk_.read("profile1.ini"), core::write_profile(read, platform::kNewline));
}

TEST_F(PlayerFilesTest, OrphanScenarioFoldersReserveIds) {
    ASSERT_TRUE(std::filesystem::create_directories(disk_.path("scenarios/profile1/41")));
    ASSERT_TRUE(disk_.write("scenarios/profile1/41/orphan.txt", "old data", error_));
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    EXPECT_EQ(p.scenario_id_floor, 41);
    EXPECT_EQ(core::copy_preset(p, 1), 42);
    core::Studio studio(p);
    const auto created = studio.create({});
    ASSERT_EQ(created, 43);
    core::delete_own(p, 43);
    core::Menu menu(p, 1, false);
    ASSERT_TRUE(menu.import_scenario(core::catalog_scenario(1)));
    EXPECT_EQ(p.scenarios.back().id, 44);
    ASSERT_TRUE(f.save(p, error_)) << error_;
    EXPECT_EQ(disk_.read("scenarios/profile1/41/orphan.txt"), "old data");
    EXPECT_EQ(disk_.read("scenarios/profile1/41/scenario.dpaim"), std::nullopt);
    core::Profile reopened = f.open(1, messages_);
    EXPECT_EQ(core::copy_preset(reopened, 1), 45);
}

TEST_F(PlayerFilesTest, LastProfileIsRemembered) {
    {
        PlayerFiles f = files();
        f.load(messages_);
        f.open(3, messages_);
    }
    PlayerFiles again = files();
    again.load(messages_);
    EXPECT_TRUE(messages_.empty());
    EXPECT_EQ(again.profile_number(), 3);
    EXPECT_TRUE(disk_.exists("profile3.ini"));
}

TEST_F(PlayerFilesTest, AiSettingsWithoutKey) {
    // Нейросеть (D-98): настройки — в aim_trainer.ini, ключ — в хранилище
    // (здесь — память): ни в одном файле папки его нет.
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    platform::KeyStore keys(false);
    const std::string key = "not-a-real-key-for-files-check";
    keys.save(core::provider_word(core::Provider::OpenAI), key, error_);
    core::AiSettings ai;
    ai.provider = core::Provider::OpenAI;
    ai.models.at(static_cast<std::size_t>(core::Provider::OpenAI)) = "gpt-6-luna";
    ai.usage.requests = 3;
    ASSERT_TRUE(f.save_ai(ai, error_)) << error_;
    ASSERT_TRUE(f.save(p, error_)) << error_;
    PlayerFiles again = files();
    again.load(messages_);
    EXPECT_EQ(again.ai(), ai);
    EXPECT_EQ(keys.load(core::provider_word(core::Provider::OpenAI)), key);
    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir_)) {
        if (!entry.is_regular_file()) continue;
        const std::optional<std::string> text =
            platform::Storage(entry.path().parent_path().string() + "/")
                .read(entry.path().filename().string());
        ASSERT_TRUE(text.has_value()) << entry.path();
        EXPECT_EQ(text.value_or(key).find(key), std::string::npos) << entry.path();
    }
}

TEST_F(PlayerFilesTest, EffectsFlagDoesNotCarryToNewProfile) {
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    p.settings.menu_effects = !core::Profile{}.settings.menu_effects;
    ASSERT_TRUE(f.save(p, error_)) << error_;
    const core::Profile other = f.open(2, messages_);
    EXPECT_EQ(other.settings.menu_effects, core::Profile{}.settings.menu_effects);
}

TEST_F(PlayerFilesTest, HistoryHasVersionHeaderAndARowPerRunAndIsReadBack) {
    PlayerFiles f = files();
    f.load(messages_);
    core::RunRecord run;
    run.summary.options = core::preset_options(4, {});
    run.summary.score = 77;
    ASSERT_TRUE(f.log_run(run, error_)) << error_;
    ASSERT_TRUE(f.log_run(run, error_)) << error_;

    const std::string csv = disk_.read("profile1_runs.csv").value_or("");
    const std::vector<std::string_view> lines = core::split_lines(csv);
    ASSERT_EQ(lines.size(), 4U);
    EXPECT_EQ(lines[0], core::kRunsVersionLine);
    EXPECT_EQ(lines[1], core::kRunsHeader);
    EXPECT_EQ(lines[2], core::run_line(run));
    // Испорченная строка пропускается, и игрок видит, сколько.
    ASSERT_TRUE(disk_.append("profile1_runs.csv", std::string("broken\n"), error_)) << error_;
    PlayerFiles again = files();
    const core::Profile p = again.load(messages_);
    EXPECT_EQ(p.runs.size(), 2U);
    EXPECT_EQ(p.runs.back().summary.score, 77);
    EXPECT_EQ(messages_.size(), 1U);
}

TEST_F(PlayerFilesTest, ExportCopiesHistoryNextToProfile) {
    PlayerFiles f = files();
    f.load(messages_);
    std::string name;
    EXPECT_FALSE(f.export_history({}, name, error_)) << "истории ещё нет";
    core::RunRecord run;
    run.summary.score = 5;
    ASSERT_TRUE(f.log_run(run, error_)) << error_;
    ASSERT_TRUE(f.export_history({.year = 2026, .month = 10, .day = 16}, name, error_)) << error_;
    EXPECT_EQ(name, "export_profile1_20261016.csv");
    EXPECT_EQ(disk_.read(name), disk_.read("profile1_runs.csv"));
}

TEST_F(PlayerFilesTest, ChangeFolderCopiesFilesAndIsRemembered) {
    const std::string other = dir_ + "other/";
    {
        PlayerFiles f = files();
        core::Profile p = f.load(messages_);
        ASSERT_EQ(core::copy_preset(p, 1), 1);
        core::main_options(p.scenarios.at(0)).lives = 27;
        ASSERT_TRUE(f.save(p, error_)) << error_;
        ASSERT_TRUE(f.log_run({}, error_)) << error_;
        const std::optional<core::Profile> moved = f.change_folder(other, kWhen, messages_);
        ASSERT_TRUE(moved.has_value());
        EXPECT_EQ(core::main_options(moved.value_or(core::Profile{}).scenarios.at(0)).lives, 27);
        EXPECT_EQ(f.folder(), other);
    }
    const platform::Storage target(other);
    EXPECT_TRUE(target.exists("profile1.ini"));
    EXPECT_TRUE(target.exists("profile1_runs.csv"));
    EXPECT_TRUE(disk_.exists("profile1.ini")) << "старая папка не тронута";
    // Перезапуск: папка — из aim_trainer.ini папки по умолчанию.
    PlayerFiles again = files();
    const core::Profile read = again.load(messages_);
    EXPECT_EQ(again.folder(), other);
    EXPECT_EQ(core::main_options(read.scenarios.at(0)).lives, 27);
    EXPECT_EQ(read.runs.size(), 1U);
}

TEST_F(PlayerFilesTest, ChangeFolderReplacesSavesThereKeepingCopies) {
    const std::string other = dir_ + "theirs/";
    const platform::Storage theirs(other);
    ASSERT_TRUE(SDL_CreateDirectory(other.c_str()));
    core::Profile their_profile;
    their_profile.settings.average_runs = 77;
    const std::string their_text = core::write_profile(their_profile, platform::kNewline);
    ASSERT_TRUE(theirs.write("profile1.ini", their_text, error_));
    ASSERT_TRUE(theirs.write("profile3.ini", their_text, error_));
    PlayerFiles f = files();
    core::Profile mine = f.load(messages_);
    mine.settings.average_runs = 33;
    ASSERT_EQ(core::copy_preset(mine, 1), 1);
    core::main_options(mine.scenarios.at(0)).lives = 5;
    ASSERT_TRUE(f.save(mine, error_)) << error_;
    messages_.clear();
    const std::optional<core::Profile> moved = f.change_folder(other, kWhen, messages_);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(core::main_options(moved.value_or(core::Profile{}).scenarios.at(0)).lives, 5)
        << "сохранения прежней папки — в новой";
    const platform::Storage backup(other + "backup_20261016_1532/");
    EXPECT_EQ(backup.read("profile1.ini"), their_text) << "заменённый файл не потерян";
    EXPECT_EQ(theirs.read("profile3.ini"), their_text) << "чего в прежней нет — не тронуто";
    EXPECT_FALSE(backup.exists("profile3.ini"));
    ASSERT_GE(messages_.size(), 2U);
    EXPECT_NE(messages_[1].find("backup_20261016_1532"), std::string::npos) << messages_[1];
}

// Реплей набора preset с одним шагом: курсор в (x, 0); замер — в hour:00.
core::Replay replay_of(int preset, double x, int hour = 9) {
    core::Replay r;
    r.run.summary.options = core::preset_options(preset, {});
    r.run.when = {.year = 2026, .month = 10, .day = 20, .hour = hour, .minute = 0, .second = 0};
    r.steps = {{.kind = core::ReplayStepKind::Update, .at = 1, .time = 1, .point = {x, 0}}};
    return r;
}

// Курсор единственного шага реплея — по нему видно, какой это реплей.
double cursor_of(const std::optional<core::Replay>& r) {
    return r ? r->steps.at(0).point.x : -1.0;
}

TEST_F(PlayerFilesTest, ReplayIsSavedReplacedAndReadBack) {
    const core::MeasureOptions classic = core::preset_options(1, {});
    {
        PlayerFiles f = files();
        f.load(messages_);
        EXPECT_FALSE(f.has_replay(classic));
        EXPECT_FALSE(f.load_replay(classic, error_)) << "реплея ещё нет";
        EXPECT_FALSE(error_.empty());
        ASSERT_TRUE(f.save_replay(replay_of(1, 10), error_)) << error_;
        ASSERT_TRUE(f.save_replay(replay_of(1, 20), error_)) << error_;
        EXPECT_TRUE(f.has_replay(classic));
        EXPECT_FALSE(f.has_replay(core::preset_options(4, {})));
    }
    const platform::Storage replays(dir_ + "replays/");
    EXPECT_TRUE(replays.exists(core::replay_file_name(1, classic)));
    // Перезапуск: реплей найден — уже рекордом «Классики» (D-87), в её
    // каталоге preset_classic (D-109); новый лучший заменил прежний.
    PlayerFiles again = files();
    const core::Profile profile = again.load(messages_);
    EXPECT_FALSE(again.has_replay(classic)) << "из replays/ — в каталог сценария";
    EXPECT_TRUE(again.replays_of(kClassic).has_record(classic));
    EXPECT_TRUE(platform::Storage(dir_ + std::string(kClassicDir))
                    .exists(core::record_replay_name(classic)));
    ASSERT_TRUE(again.has_record(profile, classic));
    EXPECT_EQ(cursor_of(again.load_record(profile, classic, error_)), 20) << error_;
    // У другого профиля — свои реплеи.
    const core::Profile second = again.open(2, messages_);
    EXPECT_FALSE(again.has_record(second, classic));
}

TEST_F(PlayerFilesTest, LastReplaysOfScenarioAreEvictedFavoritesStay) {
    // Последние — сверх «Хранить последних» старые вон; избранное —
    // переименование, не вытесняется; номер сценария — каталог (D-87).
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    core::Scenario& classic = *core::find_scenario(p, kClassic);
    classic.keep = 2;
    for (int hour = 10; hour <= 12; ++hour)
        ASSERT_TRUE(f.save_run(replay_of(1, hour, hour), p, kClassic, false, error_)) << error_;
    const platform::Storage folder(dir_ + std::string(kClassicDir));
    EXPECT_FALSE(folder.exists("last_20261020-100000.replay")) << "третий — сверх двух";
    EXPECT_TRUE(folder.exists("last_20261020-110000.replay"));
    const core::LocalTime eleven = replay_of(1, 0, 11).run.when;
    ASSERT_TRUE(f.toggle_favorite(kClassic, eleven, classic.keep, error_)) << error_;
    EXPECT_TRUE(folder.exists("fav_20261020-110000.replay"));
    ASSERT_TRUE(f.save_run(replay_of(1, 13, 13), p, kClassic, false, error_)) << error_;
    ASSERT_TRUE(f.save_run(replay_of(1, 14, 14), p, kClassic, false, error_)) << error_;
    const core::ScenarioReplays shelf = f.replays_of(kClassic);
    ASSERT_EQ(shelf.runs.size(), 3U) << "две последних и избранный";
    EXPECT_EQ(shelf.favorites(), 1);
    EXPECT_TRUE(shelf.records.empty());
    EXPECT_EQ(cursor_of(f.load_run(kClassic, eleven, error_)), 11) << error_;
    EXPECT_FALSE(f.load_run(kClassic, replay_of(1, 0, 10).run.when, error_)) << "вытеснен";
    // Перезапуск: тот же каталог; «Хранить последних: 1» — лишний вон.
    PlayerFiles again = files();
    again.load(messages_);
    EXPECT_EQ(again.replays_of(kClassic).runs.size(), 3U);
    ASSERT_TRUE(again.keep_last(kClassic, 1, error_)) << error_;
    EXPECT_FALSE(folder.exists("last_20261020-130000.replay"));
    EXPECT_TRUE(folder.exists("last_20261020-140000.replay"));
    // Снятое избранное — снова последний и вытесняется.
    ASSERT_TRUE(again.toggle_favorite(kClassic, eleven, 1, error_)) << error_;
    EXPECT_FALSE(folder.exists("fav_20261020-110000.replay"));
    EXPECT_FALSE(folder.exists("last_20261020-110000.replay")) << "старше последнего";
    // Хранить 0 — последних не пишется.
    classic.keep = 0;
    ASSERT_TRUE(again.save_run(replay_of(1, 15, 15), p, kClassic, false, error_)) << error_;
    EXPECT_FALSE(folder.exists("last_20261020-150000.replay"));
}

TEST_F(PlayerFilesTest, SameSecondRunsGetAttemptNumbers) {
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    ASSERT_TRUE(f.save_run(replay_of(1, 1), p, kClassic, false, error_)) << error_;
    ASSERT_TRUE(f.save_run(replay_of(1, 2), p, kClassic, false, error_)) << error_;
    const platform::Storage folder(dir_ + std::string(kClassicDir));
    EXPECT_TRUE(folder.exists("last_20261020-090000.replay"));
    EXPECT_TRUE(folder.exists("last_20261020-090000_2.replay"));
}

TEST_F(PlayerFilesTest, RunOfOtherParamsOrWithoutScenarioWritesNoLast) {
    // Замер не тех параметров, что у сценария, или без сценария — без
    // последнего; рекорд без сценария — в replays/ (D-95).
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    ASSERT_TRUE(f.save_run(replay_of(4, 1), p, kClassic, false, error_)) << error_;
    ASSERT_TRUE(f.save_run(replay_of(1, 2), p, std::nullopt, false, error_)) << error_;
    EXPECT_TRUE(f.replays_of(kClassic).runs.empty());
    EXPECT_EQ(f.replays_of(kClassic).total(), 0);
    ASSERT_TRUE(f.save_run(replay_of(1, 3), p, std::nullopt, true, error_)) << error_;
    EXPECT_TRUE(f.has_replay(core::preset_options(1, {})));
}

TEST_F(PlayerFilesTest, RecordIsWithTheScenarioWhoSetIt) {
    // Рекорд у набора один (D-87): у того, кто его поставил; у прочих
    // сценариев тех же параметров и в replays/ прежний удаляется.
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    const int twin = core::copy_preset(p, 1);
    ASSERT_GT(twin, 0);
    const core::MeasureOptions classic = core::preset_options(1, {});
    ASSERT_TRUE(f.save_run(replay_of(1, 10), p, kClassic, true, error_)) << error_;
    EXPECT_TRUE(f.replays_of(kClassic).has_record(classic));
    EXPECT_EQ(cursor_of(f.load_record(p, classic, error_)), 10) << error_;
    ASSERT_TRUE(f.save_run(replay_of(1, 20, 10), p, twin, true, error_)) << error_;
    EXPECT_FALSE(f.replays_of(kClassic).has_record(classic));
    EXPECT_TRUE(f.replays_of(twin).has_record(classic));
    EXPECT_EQ(cursor_of(f.load_record(p, classic, error_)), 20);
    ASSERT_TRUE(f.save_run(replay_of(1, 30, 11), p, std::nullopt, true, error_));
    EXPECT_FALSE(f.replays_of(twin).has_record(classic))
        << "рекорд без сценария — только в replays/";
    EXPECT_TRUE(f.has_record(p, classic));
    EXPECT_EQ(cursor_of(f.load_record(p, classic, error_)), 30);
    ASSERT_TRUE(f.save_run(replay_of(1, 40, 12), p, kClassic, true, error_)) << error_;
    EXPECT_FALSE(f.has_replay(classic)) << "в replays/ прежний — вон";
    EXPECT_EQ(cursor_of(f.load_record(p, classic, error_)), 40);
}

TEST_F(PlayerFilesTest, OldReplaysGoToFirstScenarioWithSameParams) {
    // Рекорд замера без сценария — в replays/ (D-87); появился сценарий с
    // теми же параметрами — рекорд у него; у набора без сценария — остаётся.
    {
        PlayerFiles f = files();
        f.load(messages_);
        ASSERT_TRUE(f.save_replay(replay_of(1, 10), error_)) << error_;
        core::Replay odd = replay_of(1, 20);
        odd.run.summary.options.lives = 3;
        ASSERT_TRUE(f.save_replay(odd, error_)) << error_;
    }
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    EXPECT_TRUE(f.replays_of(kClassic).has_record(core::preset_options(1, {})));
    EXPECT_TRUE(platform::Storage(dir_ + std::string(kClassicDir))
                    .exists(core::record_replay_name(core::preset_options(1, {}))));
    EXPECT_FALSE(f.has_replay(core::preset_options(1, {})));
    core::MeasureOptions odd = core::preset_options(1, {});
    odd.lives = 3;
    EXPECT_TRUE(f.has_replay(odd)) << "сценария нет — в replays/";
    EXPECT_EQ(cursor_of(f.load_record(p, odd, error_)), 20);
}

TEST_F(PlayerFilesTest, ChangedParamsHandTheRecordOver) {
    // Параметры своего сценария сменились (D-95): рекорд прежних — к
    // другому сценарию с ними (и к предустановленному, D-109), нет такого
    // — в replays/.
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    const int own = core::copy_preset(p, 1);
    core::Scenario& mine = *core::find_scenario(p, own);
    const core::MeasureOptions classic = core::preset_options(1, {});
    ASSERT_TRUE(f.save_run(replay_of(1, 10), p, own, true, error_)) << error_;
    core::main_options(mine) = core::preset_options(4, {});
    ASSERT_TRUE(f.scenario_changed(p, own, classic, error_)) << error_;
    EXPECT_FALSE(f.replays_of(own).has_record(classic));
    EXPECT_TRUE(f.replays_of(kClassic).has_record(classic)) << "«Классика» играет его";
    EXPECT_EQ(cursor_of(f.load_record(p, classic, error_)), 10);
    // Тот же путь у «Флика».
    ASSERT_TRUE(f.save_run(replay_of(4, 40), p, own, true, error_)) << error_;
    const core::MeasureOptions flick = core::preset_options(4, {});
    core::main_options(mine) = classic;
    ASSERT_TRUE(f.scenario_changed(p, own, flick, error_)) << error_;
    EXPECT_FALSE(f.replays_of(own).has_record(flick));
    EXPECT_TRUE(f.replays_of(kFlick).has_record(flick));
    EXPECT_EQ(cursor_of(f.load_record(p, flick, error_)), 40);
    // Набор, которого никто больше не играет, — в replays/.
    core::Replay odd = replay_of(1, 50);
    odd.run.summary.options.lives = 3;
    core::main_options(mine) = odd.run.summary.options;
    ASSERT_TRUE(f.save_run(odd, p, own, true, error_)) << error_;
    core::main_options(mine) = classic;
    ASSERT_TRUE(f.scenario_changed(p, own, odd.run.summary.options, error_)) << error_;
    EXPECT_TRUE(f.has_replay(odd.run.summary.options));
}

TEST_F(PlayerFilesTest, DeletedScenarioTakesItsReplaysAndChangeFolderCopiesThem) {
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    const int own = core::copy_preset(p, 1);
    ASSERT_TRUE(f.save_run(replay_of(1, 10), p, own, true, error_)) << error_;
    ASSERT_TRUE(f.save_run(replay_of(4, 20), p, kFlick, false, error_)) << error_;
    EXPECT_EQ(f.replays_of(own).total(), 2) << "последний и рекорд";
    ASSERT_TRUE(f.delete_scenario(own, error_)) << error_;
    EXPECT_FALSE(platform::Storage(dir_).exists(std::format("scenarios/profile1/{}", own)));
    EXPECT_EQ(f.replays_of(own).total(), 0);
    const std::string other = dir_ + "other/";
    ASSERT_TRUE(f.change_folder(other, kWhen, messages_).has_value());
    EXPECT_TRUE(platform::Storage(other + "scenarios/profile1/preset_flick/")
                    .exists("last_20261020-090000.replay"));
    EXPECT_EQ(f.replays_of(kFlick).runs.size(), 1U);
}

TEST_F(PlayerFilesTest, BrokenReplayIsReported) {
    PlayerFiles f = files();
    f.load(messages_);
    ASSERT_TRUE(f.save_replay(replay_of(1, 10), error_)) << error_;
    const platform::Storage replays(dir_ + "replays/");
    const std::string name = core::replay_file_name(1, core::preset_options(1, {}));
    ASSERT_TRUE(replays.write(name, "broken", error_));
    EXPECT_FALSE(f.load_replay(core::preset_options(1, {}), error_));
    EXPECT_NE(error_.find("повреждён"), std::string::npos) << error_;
}

TEST_F(PlayerFilesTest, ChangeFolderCopiesReplaysKeepingTheirs) {
    const std::string other = dir_ + "theirs/";
    const std::string name = core::replay_file_name(1, core::preset_options(1, {}));
    const std::string theirs_text = core::write_replay(replay_of(1, 99), platform::kNewline);
    ASSERT_TRUE(SDL_CreateDirectory((other + "replays").c_str()));
    ASSERT_TRUE(platform::Storage(other + "replays/").write(name, theirs_text, error_)) << error_;
    PlayerFiles f = files();
    f.load(messages_);
    ASSERT_TRUE(f.save_replay(replay_of(1, 10), error_)) << error_;
    ASSERT_TRUE(f.save_replay(replay_of(4, 30), error_)) << error_;
    const std::optional<core::Profile> moved = f.change_folder(other, kWhen, messages_);
    ASSERT_TRUE(moved.has_value());
    const core::Profile& list = moved.value_or(core::Profile{});
    EXPECT_TRUE(f.has_record(list, core::preset_options(4, {})));
    EXPECT_EQ(cursor_of(f.load_record(list, core::preset_options(1, {}), error_)), 10)
        << "реплеи прежней папки — в новой";
    EXPECT_EQ(platform::Storage(other + "backup_20261016_1532/replays/").read(name), theirs_text)
        << "заменённый реплей не потерян";
}

TEST_F(PlayerFilesTest, PlayerThemesAreListedReadAndMoved) {
    ASSERT_TRUE(SDL_CreateDirectory((dir_ + "themes").c_str()));
    const platform::Storage themes(dir_ + "themes/");
    ASSERT_TRUE(themes.write("лес.ini", "background=#002000\n", error_)) << error_;
    ASSERT_TRUE(themes.write("дождь.ini", "base=neon\n", error_)) << error_;
    ASSERT_TRUE(themes.write("заметки.txt", "не тема", error_)) << error_;
    PlayerFiles f = files();
    f.load(messages_);
    EXPECT_EQ(f.themes(), (std::vector<std::string>{"дождь", "лес"})) << "только .ini, по алфавиту";
    EXPECT_EQ(f.read_theme("лес"), "background=#002000\n");
    EXPECT_FALSE(f.read_theme("нет такой"));
    // Темы переезжают вместе с сохранениями (D-44).
    const std::string other = dir_ + "other/";
    ASSERT_TRUE(f.change_folder(other, kWhen, messages_).has_value());
    EXPECT_EQ(f.themes(), (std::vector<std::string>{"дождь", "лес"}));
    EXPECT_TRUE(platform::Storage(other + "themes/").exists("лес.ini"));
    EXPECT_FALSE(platform::Storage(other + "themes/").exists("заметки.txt"));
}

TEST_F(PlayerFilesTest, WindowIsSavedWithoutLosingProfileAndFolder) {
    PlayerFiles f = files();
    f.load(messages_);
    EXPECT_FALSE(f.window()) << "первый запуск — окна нет";
    std::vector<std::string> m;
    f.open(3, m);
    const core::WindowState w{
        .window = {.x = 10, .y = 20, .w = 1280, .h = 720}, .maximized = true, .fullscreen = false};
    ASSERT_TRUE(f.save_window(w, error_)) << error_;
    const core::AppState state = core::read_app_state(disk_.read("aim_trainer.ini").value_or(""));
    EXPECT_EQ(state.last_profile, 3);
    EXPECT_EQ(state.window, w);
    // Смена профиля окно не стирает; следующий запуск его знает (D-53).
    f.open(2, m);
    PlayerFiles again = files();
    again.load(messages_);
    EXPECT_EQ(again.profile_number(), 2);
    EXPECT_EQ(again.window(), w);
}

TEST_F(PlayerFilesTest, LanguageIsSavedAndReadBack) {
    PlayerFiles f = files();
    f.load(messages_);
    EXPECT_EQ(f.language(), std::nullopt) << "первый запуск — язык системы";
    std::vector<std::string> m;
    f.open(2, m);
    ASSERT_TRUE(f.save_language(core::Lang::En, error_)) << error_;
    PlayerFiles again = files();
    again.load(messages_);
    EXPECT_EQ(again.language(), core::Lang::En);
    EXPECT_EQ(again.profile_number(), 2) << "последний профиль — как был";
}

TEST_F(PlayerFilesTest, HardwareSetsAreSavedCycledAndReadBack) {
    // Наборы оборудования (D-89) — в aim_trainer.ini: новый выбран, по кругу
    // — следующий, после последнего — без поправки; старше восьми — уходят.
    PlayerFiles f = files();
    f.load(messages_);
    EXPECT_FALSE(f.current_hardware());
    ASSERT_TRUE(f.add_hardware({.name = "Первый", .monitor_ms = 4.0, .date = {}}, error_))
        << error_;
    ASSERT_TRUE(f.add_hardware({.name = "Второй", .mouse_ms = 1.5, .date = {}}, error_)) << error_;
    EXPECT_EQ(f.current_hardware().value_or(core::HardwareSet{}).name, "Второй");
    ASSERT_TRUE(f.next_hardware(error_));
    EXPECT_FALSE(f.current_hardware()) << "после последнего — без поправки";
    ASSERT_TRUE(f.next_hardware(error_));
    EXPECT_EQ(f.current_hardware().value_or(core::HardwareSet{}).name, "Первый");
    PlayerFiles again = files();
    again.load(messages_);
    EXPECT_EQ(again.hardware().size(), 2U);
    EXPECT_EQ(again.current_hardware().value_or(core::HardwareSet{}).name, "Первый");
    for (int i = 0; i < core::kMaxHardwareSets; ++i)
        ASSERT_TRUE(again.add_hardware({.name = std::format("Набор {}", i), .date = {}}, error_));
    EXPECT_EQ(again.hardware().size(), static_cast<std::size_t>(core::kMaxHardwareSets));
    EXPECT_EQ(again.hardware().front().name, "Набор 0") << "самые старые ушли";
    EXPECT_EQ(again.current_hardware().value_or(core::HardwareSet{}).name, "Набор 7");
}

TEST_F(PlayerFilesTest, LanguageIsKnownBeforeTheProfileLoads) {
    // Язык — до загрузки профиля: её уведомления пишутся уже на нём (D-54).
    PlayerFiles f = files();
    f.load(messages_);
    ASSERT_TRUE(f.save_language(core::Lang::En, error_)) << error_;
    PlayerFiles again = files();
    again.read_state();
    EXPECT_EQ(again.language(), core::Lang::En) << "ещё до load";
    std::vector<std::string> m;
    again.load(m);
    EXPECT_EQ(again.language(), core::Lang::En);
}

TEST_F(PlayerFilesTest, EditorThemeIsWrittenOldTextKeptAsBackup) {
    PlayerFiles f = files();
    f.load(messages_);
    // Папки тем ещё нет — создаётся; тема — в списке сразу (D-51).
    ASSERT_TRUE(f.save_theme("Своя 1", "background=#000000\n", error_)) << error_;
    EXPECT_EQ(f.themes(), (std::vector<std::string>{"Своя 1"}));
    EXPECT_EQ(f.read_theme("Своя 1"), "background=#000000\n");
    const platform::Storage themes(dir_ + "themes/");
    EXPECT_FALSE(themes.exists("Своя 1.ini.bak")) << "прежнего файла не было";
    // Тот же текст — копии не нужно; другой — прежний текст в .bak.
    ASSERT_TRUE(f.save_theme("Своя 1", "background=#000000\n", error_)) << error_;
    EXPECT_FALSE(themes.exists("Своя 1.ini.bak"));
    ASSERT_TRUE(f.save_theme("Своя 1", "background=#FFFFFF\n", error_)) << error_;
    EXPECT_EQ(themes.read("Своя 1.ini.bak"), "background=#000000\n");
    EXPECT_EQ(f.read_theme("Своя 1"), "background=#FFFFFF\n");
    EXPECT_EQ(f.themes(), (std::vector<std::string>{"Своя 1"})) << ".bak — не тема";
}

TEST_F(PlayerFilesTest, SecondChangeInAMinuteGetsItsOwnBackup) {
    const std::string other = dir_ + "other/";
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    ASSERT_EQ(core::copy_preset(p, 1), 1);
    // Туда-обратно с правкой профиля: в папке по умолчанию заменяется дважды.
    for (const std::string& to : {other, dir_, other, dir_}) {
        ++core::main_options(p.scenarios.at(0)).lives;
        ++p.settings.average_runs;
        ASSERT_TRUE(f.save(p, error_)) << error_;
        ASSERT_TRUE(f.change_folder(to, kWhen, messages_).has_value()) << to;
    }
    EXPECT_TRUE(platform::Storage(dir_ + "backup_20261016_1532/").exists("profile1.ini"));
    EXPECT_TRUE(platform::Storage(dir_ + "backup_20261016_1532_2/").exists("profile1.ini"));
    EXPECT_TRUE(platform::Storage(dir_ + "backup_20261016_1532_2/scenarios/profile1/1/")
                    .exists("scenario.dpaim"))
        << "файл сценария — тоже с копией (D-97)";
    EXPECT_EQ(core::main_options(f.load(messages_).scenarios.at(0)).lives,
              core::preset_options(1, {}).lives + 4);
}

TEST_F(PlayerFilesTest, UnreadableOldFolderKeepsTheChoice) {
    const std::string target = dir_.substr(0, dir_.size() - 1) + "_target/";
    PlayerFiles f = files();
    f.load(messages_);
    std::filesystem::remove_all(dir_);  // папку сохранений унесли из-под программы
    messages_.clear();
    EXPECT_FALSE(f.change_folder(target, kWhen, messages_).has_value())
        << "пустой список — не «0 файлов»";
    EXPECT_EQ(f.folder(), dir_);
    EXPECT_EQ(messages_.size(), 1U);
    std::filesystem::remove_all(target);
}

TEST_F(PlayerFilesTest, SameFolderIsNotAChange) {
    PlayerFiles f = files();
    f.load(messages_);
    messages_.clear();
    EXPECT_FALSE(f.change_folder(dir_, kWhen, messages_).has_value());
    EXPECT_EQ(messages_.size(), 1U) << "игрок видит, что папка та же";
}

TEST_F(PlayerFilesTest, UnreadableFileOfNewFolderKeepsOldFolder) {
    // Файл новой папки не читается — без его копии в backup_… заменять его
    // нельзя (D-35): папка прежняя.
    PlayerFiles f = files();
    f.load(messages_);
    const std::string other = dir_ + "other/";
    ASSERT_TRUE(SDL_CreateDirectory((other + "profile1.ini").c_str()));
    messages_.clear();
    EXPECT_FALSE(f.change_folder(other, kWhen, messages_).has_value());
    EXPECT_EQ(f.folder(), dir_);
    ASSERT_EQ(messages_.size(), 1U);
}

TEST_F(PlayerFilesTest, BackToDefaultFolderForgetsTheChoice) {
    PlayerFiles f = files();
    f.load(messages_);
    ASSERT_TRUE(f.change_folder(dir_ + "other/", kWhen, messages_).has_value());
    ASSERT_TRUE(f.change_folder(dir_, kWhen, messages_).has_value());
    EXPECT_EQ(f.folder(), dir_);
    const core::AppState state = core::read_app_state(disk_.read("aim_trainer.ini").value_or(""));
    EXPECT_TRUE(state.data_dir.empty()) << "папке по умолчанию строка DataDir не нужна";
}

TEST_F(PlayerFilesTest, UnavailableChosenFolderFallsBackToDefault) {
    ASSERT_TRUE(disk_.write("aim_trainer.ini",
                            core::write_app_state({.last_profile = 1,
                                                   .data_dir = dir_ + "file_not_dir",
                                                   .window = {},
                                                   .language = {},
                                                   .hardware = {},
                                                   .hardware_selected = 0,
                                                   .ai = {},
                                                   .dock = {}},
                                                  platform::kNewline),
                            error_));
    ASSERT_TRUE(disk_.write("file_not_dir", "x", error_));
    PlayerFiles f = files();
    f.load(messages_);
    EXPECT_EQ(f.folder(), dir_);
    ASSERT_EQ(messages_.size(), 1U);
}

TEST_F(PlayerFilesTest, MissingChosenFolderIsNotRecreatedAndChoiceStays) {
    // Флешка вынута: папка по умолчанию с уведомлением, пустая папка заново
    // не создаётся, выбор в aim_trainer.ini остаётся — со вставленной
    // флешкой следующий запуск снова в ней (D-33).
    const std::string chosen = dir_ + "usb/saves/";
    ASSERT_TRUE(disk_.write("aim_trainer.ini",
                            core::write_app_state({.last_profile = 1,
                                                   .data_dir = chosen,
                                                   .window = {},
                                                   .language = {},
                                                   .hardware = {},
                                                   .hardware_selected = 0,
                                                   .ai = {},
                                                   .dock = {}},
                                                  platform::kNewline),
                            error_));
    {
        PlayerFiles f = files();
        f.load(messages_);
        EXPECT_EQ(f.folder(), dir_);
        ASSERT_EQ(messages_.size(), 1U);
        EXPECT_FALSE(disk_.exists("usb")) << "пропавшая папка не создана";
        EXPECT_EQ(core::read_app_state(disk_.read("aim_trainer.ini").value_or("")).data_dir,
                  chosen);
    }
    ASSERT_TRUE(SDL_CreateDirectory(chosen.c_str()));
    messages_.clear();
    PlayerFiles back = files();
    back.load(messages_);
    EXPECT_EQ(back.folder(), chosen);
    EXPECT_TRUE(messages_.empty());
}

TEST_F(PlayerFilesTest, SameFolderWithOrWithoutTrailingSeparator) {
    // Диалог отдаёт путь без разделителя на конце, SDL_GetPrefPath — с ним
    // (§10): та же папка — уведомление, а не копирование в саму себя.
    PlayerFiles f = files();
    f.load(messages_);
    messages_.clear();
    std::string bare = dir_;
    bare.pop_back();
    EXPECT_FALSE(f.change_folder(bare, kWhen, messages_).has_value());
    ASSERT_EQ(messages_.size(), 1U);
    EXPECT_EQ(messages_[0], core::tr("Эта папка уже — папка сохранений"));
}

TEST_F(PlayerFilesTest, UnreadableProfileIsNotOverwritten) {
    // Файл профиля есть, но не читается (здесь — каталог с его именем;
    // права файла тесту под root не помеха): умолчания поверх не пишутся.
    ASSERT_TRUE(SDL_CreateDirectory((dir_ + "profile1.ini").c_str()));
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    ASSERT_EQ(messages_.size(), 1U);
    EXPECT_FALSE(f.save(p, error_));
    EXPECT_EQ(error_, core::tr("файл профиля не прочитан"));
    // Другой профиль пишется как обычно.
    messages_.clear();
    const core::Profile other = f.open(2, messages_);
    EXPECT_TRUE(messages_.empty());
    EXPECT_TRUE(f.save(other, error_)) << error_;
}

TEST_F(PlayerFilesTest, UnreadableHistoryStopsRunsAndReplays) {
    // Без истории рекорды не известны: замер стал бы «новым рекордом» и
    // затёр реплей набора — ни строк, ни реплеев.
    ASSERT_TRUE(SDL_CreateDirectory((dir_ + "profile1_runs.csv").c_str()));
    PlayerFiles f = files();
    f.load(messages_);
    ASSERT_EQ(messages_.size(), 1U);
    EXPECT_FALSE(f.log_run({}, error_));
    EXPECT_EQ(error_, core::tr("история не прочитана"));
    error_.clear();
    EXPECT_FALSE(f.save_replay(replay_of(1, 10), error_));
    EXPECT_FALSE(error_.empty());
    error_.clear();
    EXPECT_FALSE(f.save_run(replay_of(1, 10), core::Profile{}, kClassic, true, error_));
    EXPECT_FALSE(error_.empty());
}

// Сессия замера здоровья с одной пробой (D-88).
core::HealthSession health_session(int minute) {
    core::HealthSession s;
    s.when = {.year = 2026, .month = 10, .day = 22, .hour = 20, .minute = minute};
    s.complete = true;
    s.hardware = "ПК";
    s.probes.push_back(
        {.signal = 1'000'000'000, .click = 1'250'000'000, .reaction_ms = 250, .net_ms = 240});
    return s;
}

TEST_F(PlayerFilesTest, FilesOfOtherVersionAreSetAside) {
    // До выпуска — без совместимости (D-108): история, файл здоровья и
    // итоги сценариев другой версии — копией profileN_old_*, и заново.
    const std::string runs = "# DP AIM Trainer runs v9\nстарое\n";
    const std::string health = "чужое\n";
    const std::string totals = "# DP AIM Trainer scenario runs v0\n";
    ASSERT_TRUE(disk_.write("profile1_runs.csv", runs, error_)) << error_;
    ASSERT_TRUE(disk_.write("profile1_health.csv", health, error_)) << error_;
    ASSERT_TRUE(disk_.write("profile1_scenario_runs.csv", totals, error_)) << error_;
    PlayerFiles f = files();
    const core::Profile p = f.load(messages_);
    EXPECT_EQ(messages_.size(), 3U);
    EXPECT_TRUE(p.runs.empty());
    EXPECT_EQ(disk_.read("profile1_old_runs.csv"), runs);
    EXPECT_EQ(disk_.read("profile1_old_health.csv"), health);
    EXPECT_EQ(disk_.read("profile1_old_scenario_runs.csv"), totals);
    EXPECT_FALSE(disk_.exists("profile1_runs.csv"));
    core::RunRecord run;
    run.summary.options = core::preset_options(4, {});
    ASSERT_TRUE(f.log_run(run, error_)) << error_;
    EXPECT_TRUE(disk_.read("profile1_runs.csv").value_or("").starts_with(core::kRunsVersionLine));
    ASSERT_TRUE(f.log_health(health_session(0), error_)) << error_;
    for (const std::string_view name :
         {"profile1_old_runs.csv", "profile1_old_health.csv", "profile1_old_scenario_runs.csv"})
        EXPECT_TRUE(core::is_player_file(name)) << "смена папки копирует: " << name;
}

TEST_F(PlayerFilesTest, HealthSessionsAreAppendedAndReadBack) {
    PlayerFiles f = files();
    EXPECT_TRUE(f.load(messages_).health.empty());
    ASSERT_TRUE(f.log_health(health_session(0), error_)) << error_;
    ASSERT_TRUE(f.log_health(health_session(5), error_)) << error_;
    const std::string csv = disk_.read("profile1_health.csv").value_or("");
    EXPECT_TRUE(csv.starts_with(core::health_file_header(platform::kNewline)));
    // Оборванная последняя строка — следующая сессия с новой строки,
    // испорченная сессия пропущена, и игрок видит, сколько.
    ASSERT_TRUE(disk_.write("profile1_health.csv", csv.substr(0, csv.size() - 4), error_));
    ASSERT_TRUE(f.log_health(health_session(9), error_)) << error_;
    PlayerFiles again = files();
    messages_.clear();
    const core::Profile p = again.load(messages_);
    ASSERT_EQ(p.health.size(), 2U);
    EXPECT_EQ(p.health.front(), health_session(0));
    EXPECT_EQ(p.health.back(), health_session(9));
    EXPECT_EQ(messages_.size(), 1U);
    EXPECT_TRUE(p.runs.empty()) << "сессии здоровья — не замеры истории";
}

TEST_F(PlayerFilesTest, ScenarioTotalsAreAppendedAndReadBack) {
    // Итоги составных сценариев (D-97): дописываются с заголовком, читаются
    // в профиль; файл не читается — не дописывается.
    core::ScenarioTotal total;
    total.when = {.year = 2026, .month = 10, .day = 22, .hour = 22};
    total.scenario = kClassic;
    total.key = "0123456789abcdef";
    total.passed = true;
    total.stages = total.stages_passed = 2;
    total.runs = 3;
    total.hits = 10;
    total.shots = 12;
    total.accuracy = 83.3;
    total.median_net_ms = 241.5;
    total.play_ms = 61'000;
    PlayerFiles f = files();
    EXPECT_TRUE(f.load(messages_).scenario_runs.empty());
    ASSERT_TRUE(f.log_scenario_run(total, error_)) << error_;
    ASSERT_TRUE(f.log_scenario_run(total, error_)) << error_;
    const std::string csv = disk_.read("profile1_scenario_runs.csv").value_or("");
    EXPECT_TRUE(csv.starts_with(core::scenario_runs_header(platform::kNewline)));
    EXPECT_NE(csv.find(",classic,0123456789abcdef,"), std::string::npos)
        << "предустановленный — словом (D-109)";
    PlayerFiles again = files();
    messages_.clear();
    const core::Profile p = again.load(messages_);
    EXPECT_TRUE(messages_.empty());
    ASSERT_EQ(p.scenario_runs.size(), 2U);
    EXPECT_EQ(p.scenario_runs.back(), total);
    EXPECT_TRUE(core::is_player_file("profile1_scenario_runs.csv")) << "смена папки копирует";

    ASSERT_TRUE(SDL_CreateDirectory((dir_ + "profile2_scenario_runs.csv").c_str()));
    messages_.clear();
    again.open(2, messages_);
    EXPECT_EQ(messages_.size(), 1U);
    EXPECT_FALSE(again.log_scenario_run(total, error_));
}

TEST_F(PlayerFilesTest, ScenarioExportAndImportFile) {
    // Экспорт (D-97, D-111): код сценария в папке сохранений; он же
    // читается «Загрузить»; не код — ошибка с местом; нет файла — ошибка.
    PlayerFiles f = files();
    core::Profile p = f.load(messages_);
    ASSERT_EQ(core::copy_preset(p, 1), 1);
    core::Scenario& classic = p.scenarios.at(0);
    classic.name = "Классика";
    classic.stages.push_back(core::stage_of(core::preset_options(0, {})));
    std::string name;
    ASSERT_TRUE(f.export_scenario(classic, kWhen, name, error_)) << error_;
    EXPECT_EQ(name, "export_scenario_1_20261016.dpaim");
    EXPECT_TRUE(core::is_player_file(name)) << "смена папки копирует";
    EXPECT_EQ(disk_.read(name), core::write_scenario_code("Классика", classic.stages, classic.about,
                                                          platform::kNewline));
    const std::optional<core::ScenarioCode> read = PlayerFiles::read_import(dir_ + name, error_);
    ASSERT_TRUE(read.has_value()) << error_;
    EXPECT_EQ(read.value_or(core::ScenarioCode{}).name, "Классика");
    EXPECT_EQ(read.value_or(core::ScenarioCode{}).stages, classic.stages);
    ASSERT_TRUE(disk_.write("чужой.dpaim", "{\n  \"dpaim\": 1,\n  oops\n}\n", error_));
    EXPECT_FALSE(PlayerFiles::read_import(dir_ + "чужой.dpaim", error_).has_value());
    EXPECT_NE(error_.find("чужой.dpaim"), std::string::npos) << error_;
    EXPECT_NE(error_.find("строка 3, столбец 3"), std::string::npos) << error_;
    EXPECT_FALSE(PlayerFiles::read_import(dir_ + "нет.dpaim", error_).has_value());
}

TEST_F(PlayerFilesTest, UnreadableHealthFileIsNotAppended) {
    ASSERT_TRUE(SDL_CreateDirectory((dir_ + "profile1_health.csv").c_str()));
    PlayerFiles f = files();
    f.load(messages_);
    EXPECT_EQ(messages_.size(), 1U);
    EXPECT_FALSE(f.log_health(health_session(0), error_));
    EXPECT_EQ(error_, core::tr("файл здоровья не прочитан"));
}

TEST_F(PlayerFilesTest, ChangeFolderCopiesTheHealthFile) {
    const std::string other = dir_ + "other/";
    PlayerFiles f = files();
    f.load(messages_);
    ASSERT_TRUE(f.log_health(health_session(0), error_)) << error_;
    const std::optional<core::Profile> moved = f.change_folder(other, kWhen, messages_);
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(moved.value_or(core::Profile{}).health.size(), 1U);
    EXPECT_EQ(platform::Storage(other).read("profile1_health.csv"),
              disk_.read("profile1_health.csv"));
}

TEST_F(PlayerFilesTest, RunAfterCutLineStartsOnNewLine) {
    // Прошлое дописывание оборвалось на полуслове: новый замер — с новой
    // строки, а не в хвост испорченной.
    PlayerFiles f = files();
    f.load(messages_);
    core::RunRecord run;
    run.summary.score = 9;
    ASSERT_TRUE(f.log_run(run, error_)) << error_;
    std::string csv = disk_.read("profile1_runs.csv").value_or("");
    // Последнее поле, запятая и конец предпоследнего: на полуслове.
    csv.resize(csv.rfind(',') - 2);
    ASSERT_TRUE(disk_.write("profile1_runs.csv", csv, error_)) << error_;
    ASSERT_TRUE(f.log_run(run, error_)) << error_;
    std::size_t skipped = 0;
    const std::vector<core::RunRecord> runs =
        core::read_runs(disk_.read("profile1_runs.csv").value_or(""), &skipped);
    EXPECT_EQ(runs.size(), 1U);
    EXPECT_EQ(skipped, 1U) << "оборванная строка — одна, новая цела";
}

TEST_F(PlayerFilesTest, NoFolderSaysSoAndKeepsProfileInMemory) {
    PlayerFiles f(std::nullopt, "no home");
    const core::Profile p = f.load(messages_);
    ASSERT_EQ(messages_.size(), 1U);
    EXPECT_NE(messages_[0].find("no home"), std::string::npos);
    EXPECT_FALSE(f.save(p, error_));
    EXPECT_FALSE(error_.empty());
    error_.clear();
    EXPECT_FALSE(f.save_theme("Своя 1", "background=#000000\n", error_));
    EXPECT_FALSE(error_.empty());
}

}  // namespace
}  // namespace aim::app
