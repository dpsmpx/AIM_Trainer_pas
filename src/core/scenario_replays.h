#pragma once

// Реплеи сценария в его каталоге (D-87, D-95): scenarios/profileN/<номер>/
// — последние замеры (last_…), избранные (fav_…) и реплей рекорда
// (record.replay). Здесь — имена файлов и что из них следует: какие
// замеры с реплеем, что вытеснить; файлы — программа
// (app/player_files.h), она же отвечает меню через ReplayShelf.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/runs.h"

namespace aim::core {

/// Каталог каталогов сценариев в папке сохранений.
inline constexpr std::string_view kScenarioFolder = "scenarios";
/// Реплей рекорда сценария — всегда отдельно (D-87).
inline constexpr std::string_view kRecordReplayName = "record.replay";

/// Каталог каталогов сценариев профиля profile — путь от папки сохранений
/// через «/»: scenarios/profileN.
std::string scenarios_folder(int profile);
/// Каталог реплеев сценария id профиля profile: scenarios/profileN/<номер>.
std::string scenario_folder(int profile, int id);
/// Файл каталога сценария — реплей замера или рекорда (смена папки, D-35).
bool is_scenario_replay_file(std::string_view name);
/// Имя файла реплея замера when: last_ГГГГММДД-ЧЧММСС.replay, избранного —
/// fav_…; attempt > 1 — второй замер той же секунды: …_2.replay.
std::string run_replay_name(bool favorite, const LocalTime& when, int attempt = 1);

/// Реплей замера в каталоге сценария.
struct ReplayEntry {
    LocalTime when;
    bool favorite = false;
    std::string file;
};

/// Что лежит в каталоге сценария.
struct ScenarioReplays {
    /// Последние и избранные — свежие первыми.
    std::vector<ReplayEntry> runs;
    bool record = false;

    /// Реплей замера when; нет — пусто (первый, если их несколько).
    [[nodiscard]] const ReplayEntry* find(const LocalTime& when) const;
    [[nodiscard]] int favorites() const;
    /// Файлов реплеев всего — с рекордом (плашка удаления сценария, D-87).
    [[nodiscard]] int total() const;
};

/// Каталог по именам его файлов: чужие имена — мимо.
ScenarioReplays scenario_replays(const std::vector<std::string>& files);
/// Последние сверх keep — самые старые: их файлы удалить. Избранные и
/// рекорд не в счёт.
std::vector<std::string> evicted_last(const ScenarioReplays& replays, int keep);
/// Замеры истории runs с избранным реплеем — свежие первыми (страница
/// сценария, «Избранные», D-95).
std::vector<std::size_t> favorite_runs(const std::vector<RunRecord>& runs,
                                       const ScenarioReplays& replays);

/// Где программа хранит реплеи сценариев — знает она; меню спрашивает,
/// у каких замеров страницы есть реплей.
class ReplayShelf {
public:
    ReplayShelf() = default;
    ReplayShelf(const ReplayShelf&) = default;
    ReplayShelf& operator=(const ReplayShelf&) = default;
    ReplayShelf(ReplayShelf&&) = default;
    ReplayShelf& operator=(ReplayShelf&&) = default;
    virtual ~ReplayShelf() = default;
    /// Каталог сценария id; нет его — пусто.
    [[nodiscard]] virtual ScenarioReplays replays_of(int id) const = 0;
};

}  // namespace aim::core
