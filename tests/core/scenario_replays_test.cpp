// Реплеи сценария в его каталоге (D-87, D-95): имена файлов, какие замеры
// с реплеем, что вытеснить, избранные замеры страницы.

#include "core/scenario_replays.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <vector>

namespace aim::core {
namespace {

LocalTime at(int day, int hour, int minute, int second) {
    return {
        .year = 2026, .month = 10, .day = day, .hour = hour, .minute = minute, .second = second};
}

TEST(ScenarioReplays, NamesAndFolder) {
    EXPECT_EQ(scenario_folder(2, 17), "scenarios/profile2/17");
    EXPECT_EQ(run_replay_name(false, at(20, 9, 5, 7)), "last_20261020-090507.replay");
    EXPECT_EQ(run_replay_name(true, at(20, 9, 5, 7)), "fav_20261020-090507.replay");
    EXPECT_EQ(run_replay_name(false, at(20, 9, 5, 7), 2), "last_20261020-090507_2.replay");
}

TEST(ScenarioReplays, FolderIndexFreshFirstForeignNamesSkipped) {
    const ScenarioReplays r = scenario_replays({
        "last_20261020-090507.replay",
        "fav_20261019-235959.replay",
        "record.replay",  // имя до этапов (D-97) — не реплей (D-108)
        "last_20261020-090507_2.replay",
        "scenario.dpaim",  // файл сценария — не реплей
        "last_20261021-000000.replay",
        "notes.txt",
        "last_20261320-090507.replay",  // нет 13-го месяца
        "last_2026102-0090507.replay",
        "fav_20261020-090507_x.replay",
        "last_20261020-090507.replay.tmp",
    });
    EXPECT_TRUE(r.records.empty());
    ASSERT_EQ(r.runs.size(), 4U);
    EXPECT_EQ(r.runs[0].file, "last_20261021-000000.replay");
    EXPECT_EQ(r.runs[1].file, "last_20261020-090507.replay");
    EXPECT_EQ(r.runs[2].file, "last_20261020-090507_2.replay") << "та же секунда — по попытке";
    EXPECT_EQ(r.runs[3].file, "fav_20261019-235959.replay");
    EXPECT_TRUE(r.runs[3].favorite);
    EXPECT_EQ(r.favorites(), 1);
    EXPECT_EQ(r.total(), 4);
    ASSERT_NE(r.find(at(19, 23, 59, 59)), nullptr);
    EXPECT_TRUE(r.find(at(19, 23, 59, 59))->favorite);
    EXPECT_EQ(r.find(at(18, 0, 0, 0)), nullptr);
}

TEST(ScenarioReplays, RecordPerSet) {
    // Наборов у сценария несколько (D-97): рекорд каждого — своим файлом.
    const MeasureOptions classic = preset_options(1, {});
    const MeasureOptions color = preset_options(0, {});
    const std::string name = record_replay_name(classic);
    EXPECT_TRUE(name.starts_with("record_"));
    EXPECT_TRUE(name.ends_with(".replay"));
    EXPECT_EQ(name.find(';'), std::string::npos);
    EXPECT_NE(record_replay_name(color), name);
    const ScenarioReplays r = scenario_replays({name, "last_20261020-090507.replay"});
    EXPECT_TRUE(r.has_record(classic));
    EXPECT_FALSE(r.has_record(color));
    EXPECT_EQ(r.total(), 2);
    for (const std::string& file :
         {name, std::string("scenario.dpaim"), std::string("scenario_corrupt_backup.txt"),
          std::string("last_20261020-090507.replay")})
        EXPECT_TRUE(is_scenario_file(file)) << file;
    EXPECT_FALSE(is_scenario_file("notes.txt"));
    EXPECT_FALSE(is_scenario_file("scenario.ini")) << "прежний файл — не наш (D-108)";
    EXPECT_FALSE(is_scenario_file("record.replay"));
    EXPECT_FALSE(is_scenario_file("record_.txt"));
}

TEST(ScenarioReplays, EvictionKeepsNewestLastFavoritesAndRecordUntouched) {
    const ScenarioReplays r = scenario_replays({
        "last_20261020-100000.replay",
        "last_20261020-110000.replay",
        "fav_20261020-090000.replay",
        "last_20261020-120000.replay",
        "record.replay",
    });
    EXPECT_TRUE(evicted_last(r, 3).empty());
    EXPECT_EQ(evicted_last(r, 2), (std::vector<std::string>{"last_20261020-100000.replay"}));
    EXPECT_EQ(evicted_last(r, 0), (std::vector<std::string>{"last_20261020-120000.replay",
                                                            "last_20261020-110000.replay",
                                                            "last_20261020-100000.replay"}));
}

TEST(ScenarioReplays, FavoriteRunsOfHistoryFreshFirst) {
    std::vector<RunRecord> runs(4);
    runs[0].when = at(18, 10, 0, 0);
    runs[1].when = at(19, 10, 0, 0);
    runs[2].when = at(20, 10, 0, 0);
    runs[3].when = at(21, 10, 0, 0);
    const ScenarioReplays r = scenario_replays({
        "fav_20261018-100000.replay", "last_20261019-100000.replay", "fav_20261021-100000.replay",
        "fav_20261017-100000.replay",  // замера нет в истории — мимо
    });
    EXPECT_EQ(favorite_runs(runs, r), (std::vector<std::size_t>{3, 0}));
}

}  // namespace
}  // namespace aim::core
