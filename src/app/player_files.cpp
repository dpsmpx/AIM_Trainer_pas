#include "app/player_files.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <utility>

#include "core/lang.h"
#include "core/profile_file.h"
#include "core/scenario_file.h"
#include "core/scenario_replays.h"
#include "core/text.h"
#include "core/theme.h"

namespace aim::app {

core::LocalTime local_now() {
    core::LocalTime t;
    SDL_Time now = 0;
    SDL_DateTime dt{};
    if (SDL_GetCurrentTime(&now) && SDL_TimeToDateTime(now, &dt, true)) {
        t = {.year = dt.year,
             .month = dt.month,
             .day = dt.day,
             .hour = dt.hour,
             .minute = dt.minute,
             .second = dt.second};
    }
    return t;
}

PlayerFiles::PlayerFiles(std::optional<platform::Storage> home, std::string problem)
    : home_(std::move(home)), storage_(home_), problem_(std::move(problem)) {}

std::string PlayerFiles::folder() const {
    return storage_ ? storage_->dir() : std::string{};
}

void PlayerFiles::read_state() {
    state_read_ = true;
    if (!home_) return;
    if (const auto state = home_->read(core::app_state_file_name()))
        remembered_ = core::read_app_state(*state);
}

core::Profile PlayerFiles::load(std::vector<std::string>& messages) {
    if (!state_read_) read_state();
    if (home_) {
        if (!remembered_.data_dir.empty()) {
            // Выбор игрока помнится и при недоступной папке: флешку вставят —
            // следующий запуск снова в ней; пропавшая папка заново не
            // создаётся (D-33).
            data_dir_ = remembered_.data_dir;
            std::string problem;
            if (auto chosen = platform::Storage::existing(remembered_.data_dir, problem)) {
                storage_ = std::move(chosen);
            } else {
                messages.push_back(
                    core::trf("Папка сохранений {} недоступна ({}): файлы — в папке по умолчанию",
                              remembered_.data_dir, problem));
            }
        }
    }
    return open(remembered_.last_profile, messages);
}

core::Profile PlayerFiles::open(int number, std::vector<std::string>& messages) {
    if (number >= 1 && number <= core::kProfileCount) number_ = number;
    if (!storage_) {
        messages.push_back(core::trf("Нет папки игрока, профиль не сохраняется: {}", problem_));
        return {};
    }
    std::string error;
    const auto save_or_say = [&](const core::Profile& profile) {
        if (!save(profile, error)) messages.push_back(core::trf("Профиль не записан: {}", error));
    };

    core::Profile profile;
    profile_locked_ = false;
    history_locked_ = false;
    const std::string profile_name = core::profile_file_name(number_);
    const std::optional<std::string> text = storage_->read(profile_name);
    if (!text && storage_->exists(profile_name)) {
        // Файл есть, но не читается (права, занят): не «нового профиля нет» —
        // умолчания поверх него не пишутся.
        profile_locked_ = true;
        messages.push_back(
            core::trf("Файл профиля {} не читается — он не перезаписывается", number_));
    } else if (!text) {
        // У нового профиля сразу появляется файл по умолчанию; файлы
        // сценариев каталогов, если остались, — его (D-97).
        settle_scenarios(profile, messages);
        save_or_say(profile);
    } else {
        core::LoadedProfile loaded = core::read_profile(*text);
        profile = std::move(loaded.profile);
        if (loaded.corrupt) {
            // Без копии испорченный файл не сбрасывается: его ещё можно спасти.
            if (storage_->write(core::corrupt_backup_file_name(number_), *text, error)) {
                messages.push_back(
                    core::trf("Профиль {} не читается: сброшен, копия сохранена", number_));
                settle_scenarios(profile, messages);
                save_or_say(profile);
            } else {
                profile_locked_ = true;
                messages.push_back(core::trf(
                    "Копия повреждённого профиля не записана: {} — он не перезаписывается", error));
            }
        } else {
            // Имя и этапы — из файлов сценариев (D-97).
            const bool settled = settle_scenarios(profile, messages);
            if (!loaded.reset_fields.empty())
                messages.push_back(core::trf("Профиль {}: неверных значений сброшено — {}", number_,
                                             loaded.reset_fields.size()));
            if (settled || !loaded.reset_fields.empty())
                save_or_say(profile);
            else if (!remember(error))
                messages.push_back(core::trf("Номер профиля не записан: {}", error));
        }
    }
    const std::optional<std::string> runs = storage_->read(history_file_name());
    if (!runs && storage_->exists(history_file_name())) {
        // Рекорды без истории не известны: каждый замер стал бы «новым
        // рекордом» и затёр реплей набора.
        history_locked_ = true;
        messages.push_back(
            core::trf("История профиля {} не читается — замеры и реплеи не записываются", number_));
    } else if (runs && !core::current_version(*runs, core::kRunsVersionLine)) {
        // Другой версии (D-108): в копию, история — заново; копия не легла —
        // не писать поверх.
        history_locked_ = !set_aside(history_file_name(), *runs, messages);
    } else if (runs) {
        std::size_t skipped = 0;
        profile.runs = core::read_runs(*runs, &skipped);
        if (skipped > 0)
            messages.push_back(core::trf("История профиля {}: испорченных строк пропущено — {}",
                                         number_, skipped));
    }
    read_health(profile, messages);
    read_scenario_runs(profile, messages);
    scan_replays(profile);
    adopt_replays(profile, messages);
    scan_themes();
    return profile;
}

void PlayerFiles::scan_themes() {
    themes_.clear();
    if (!storage_ || !storage_->exists(core::kThemeFolder)) return;
    std::string error;
    const platform::Storage folder(storage_->path(core::kThemeFolder) + "/");
    if (const std::optional<std::vector<std::string>> names = folder.files(error)) {
        for (const std::string& file : *names)
            if (std::optional<std::string> name = core::theme_name_of_file(file))
                themes_.push_back(std::move(*name));
    }
    std::sort(themes_.begin(), themes_.end());
}

std::optional<std::string> PlayerFiles::read_theme(std::string_view name) const {
    if (!storage_) return std::nullopt;
    const platform::Storage folder(storage_->path(core::kThemeFolder) + "/");
    return folder.read(std::string(name) + ".ini");
}

bool PlayerFiles::save_theme(std::string_view name, std::string_view text, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    const std::optional<platform::Storage> folder =
        platform::Storage::open(storage_->path(core::kThemeFolder), error);
    if (!folder) return false;
    const std::string file = std::string(name) + ".ini";
    if (const std::optional<std::string> old = folder->read(file);
        old && *old != text && !folder->write(file + ".bak", *old, error)) {
        return false;
    }
    if (!folder->write(file, text, error)) return false;
    scan_themes();
    return true;
}

void PlayerFiles::scan_replays(core::Profile& profile) {
    replays_.clear();
    shelf_.clear();
    if (!storage_) return;
    // Папка не читается — реплеев как будто нет: щелчок по набору скажет,
    // что файла нет.
    std::string error;
    if (storage_->exists(core::kReplayFolder)) {
        const platform::Storage folder(storage_->path(core::kReplayFolder) + "/");
        if (const std::optional<std::vector<std::string>> names = folder.files(error))
            replays_.insert(names->begin(), names->end());
    }
    // Каталоги сценариев профиля (D-87): имя — номер своего или
    // preset_<слово> предустановленного (D-109).
    const std::string parent = core::scenarios_folder(number_);
    if (!storage_->exists(parent)) return;
    const platform::Storage folder(storage_->path(parent) + "/");
    if (const std::optional<std::vector<std::string>> ids = folder.folders(error)) {
        for (const std::string& name : *ids) {
            if (const std::optional<int> id = core::parse_scenario_folder(name)) {
                profile.scenario_id_floor = std::max(profile.scenario_id_floor, *id);
                scan_scenario(*id);
            }
        }
    }
}

void PlayerFiles::scan_scenario(int id) {
    std::string error;
    const std::optional<platform::Storage> folder = scenario_storage(id, false, error);
    const std::optional<std::vector<std::string>> names =
        folder ? folder->files(error) : std::nullopt;
    core::ScenarioReplays found =
        core::scenario_replays(names.value_or(std::vector<std::string>{}));
    if (found.total() > 0)
        shelf_[id] = std::move(found);
    else
        shelf_.erase(id);
}

std::optional<platform::Storage> PlayerFiles::scenario_storage(int id, bool create,
                                                               std::string& error) const {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return std::nullopt;
    }
    const std::string sub = core::scenario_folder(number_, id);
    if (create) return platform::Storage::open(storage_->path(sub), error);
    if (!storage_->exists(sub)) return std::nullopt;
    return platform::Storage(storage_->path(sub) + "/");
}

bool PlayerFiles::move_file(const platform::Storage& from, std::string_view from_name,
                            const platform::Storage& to, std::string_view to_name,
                            std::string& error) {
    const std::optional<std::string> text = from.read(from_name);
    if (!text) {
        error = core::trf("{} не читается", from_name);
        return false;
    }
    return to.write(to_name, *text, error) && from.remove(from_name, error);
}

void PlayerFiles::adopt_replays(const core::Profile& profile, std::vector<std::string>& messages) {
    if (!storage_ || history_locked_) return;
    const platform::Storage legacy(storage_->path(core::kReplayFolder) + "/");
    for (const core::Scenario* sp : core::every_scenario(profile)) {
        const core::Scenario& s = *sp;
        // Реплей набора из replays/ — первому сценарию профиля, который его
        // играет, без своего (D-87).
        for (const core::MeasureOptions& set : core::scenario_sets(s)) {
            const std::string name = core::replay_file_name(number_, set);
            if (!replays_.contains(name) || replays_of(s.id).has_record(set)) continue;
            std::string error;
            const std::optional<platform::Storage> folder = scenario_storage(s.id, true, error);
            if (!folder ||
                !move_file(legacy, name, *folder, core::record_replay_name(set), error)) {
                messages.push_back(
                    core::trf("Реплей рекорда не перенесён в каталог сценария: {}", error));
                continue;
            }
            replays_.erase(name);
            scan_scenario(s.id);
        }
    }
}

core::ScenarioReplays PlayerFiles::replays_of(int id) const {
    const auto it = shelf_.find(id);
    return it == shelf_.end() ? core::ScenarioReplays{} : it->second;
}

bool PlayerFiles::save_run(const core::Replay& replay, const core::Profile& profile,
                           std::optional<int> scenario, bool new_best, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    if (history_locked_) {
        error = core::tr("история не прочитана");
        return false;
    }
    const core::MeasureOptions& options = replay.run.summary.options;
    const std::string record = core::record_replay_name(options);
    const auto same = [&](const core::Scenario& s) { return core::plays_set(s, options); };
    const std::vector<const core::Scenario*> scenarios = core::every_scenario(profile);
    const core::Scenario* found = scenario ? core::find_scenario(profile, *scenario) : nullptr;
    const core::Scenario* played = found != nullptr && same(*found) ? found : nullptr;
    const std::string text = core::write_replay(replay, platform::kNewline);
    bool ok = true;
    // Рекорд у набора один (D-87): прежний — у прочих сценариев и в
    // replays/ — вон.
    if (new_best) {
        for (const core::Scenario* s : scenarios) {
            if (!same(*s) || s == played || !replays_of(s->id).has_record(options)) continue;
            if (const auto folder = scenario_storage(s->id, false, error))
                ok = folder->remove(record, error) && ok;
            scan_scenario(s->id);
        }
        if (played != nullptr) {
            const std::string legacy = core::replay_file_name(number_, options);
            if (replays_.contains(legacy)) {
                const platform::Storage folder(storage_->path(core::kReplayFolder) + "/");
                ok = folder.remove(legacy, error) && ok;
                replays_.erase(legacy);
            }
        }
    }
    if (played == nullptr) return ok && (!new_best || save_replay(replay, error));
    const std::optional<platform::Storage> created = scenario_storage(played->id, true, error);
    if (!created) return false;
    const platform::Storage& folder = *created;
    if (new_best) ok = folder.write(record, text, error) && ok;
    // Последний — если их вообще хранить; вторая запись той же секунды — с
    // номером попытки.
    if (played->keep > 0) {
        int attempt = 1;
        while (folder.exists(core::run_replay_name(false, replay.run.when, attempt)) ||
               folder.exists(core::run_replay_name(true, replay.run.when, attempt)))
            ++attempt;
        ok =
            folder.write(core::run_replay_name(false, replay.run.when, attempt), text, error) && ok;
    }
    scan_scenario(played->id);
    return keep_last(played->id, played->keep, error) && ok;
}

std::optional<core::Replay> PlayerFiles::load_record(const core::Profile& profile,
                                                     const core::MeasureOptions& options,
                                                     std::string& error) const {
    for (const core::Scenario* s : core::every_scenario(profile)) {
        if (!core::plays_set(*s, options) || !replays_of(s->id).has_record(options)) continue;
        const std::optional<platform::Storage> folder = scenario_storage(s->id, false, error);
        const std::optional<std::string> text =
            folder ? folder->read(core::record_replay_name(options)) : std::nullopt;
        if (!text) {
            error = core::tr("Реплей сценария не читается");
            return std::nullopt;
        }
        std::optional<core::Replay> replay = core::read_replay(*text);
        if (!replay) error = core::tr("Реплей сценария повреждён");
        return replay;
    }
    return load_replay(options, error);
}

bool PlayerFiles::has_record(const core::Profile& profile,
                             const core::MeasureOptions& options) const {
    return has_replay(options) ||
           std::ranges::any_of(core::every_scenario(profile), [&](const core::Scenario* s) {
               return core::plays_set(*s, options) && replays_of(s->id).has_record(options);
           });
}

std::optional<core::Replay> PlayerFiles::load_run(int id, const core::LocalTime& when,
                                                  std::string& error) const {
    const core::ScenarioReplays shelf = replays_of(id);
    const core::ReplayEntry* entry = shelf.find(when);
    const std::optional<platform::Storage> folder =
        entry != nullptr ? scenario_storage(id, false, error) : std::nullopt;
    const std::optional<std::string> text =
        folder && entry != nullptr ? folder->read(entry->file) : std::nullopt;
    if (!text) {
        error = core::tr("Реплей замера не читается");
        return std::nullopt;
    }
    std::optional<core::Replay> replay = core::read_replay(*text);
    if (!replay) error = core::tr("Реплей замера повреждён");
    return replay;
}

bool PlayerFiles::toggle_favorite(int id, const core::LocalTime& when, int keep,
                                  std::string& error) {
    const core::ScenarioReplays shelf = replays_of(id);
    const core::ReplayEntry* entry = shelf.find(when);
    const std::optional<platform::Storage> folder =
        entry != nullptr ? scenario_storage(id, false, error) : std::nullopt;
    if (!folder || entry == nullptr) {
        error = core::tr("Реплея замера нет");
        return false;
    }
    // Тот же файл, другая приставка: last_… ↔ fav_….
    const std::string& name = entry->file;
    const std::string renamed =
        entry->favorite ? "last_" + name.substr(4) : "fav_" + name.substr(5);
    const bool ok = folder->rename(name, renamed, error);
    scan_scenario(id);
    return ok && keep_last(id, keep, error);
}

bool PlayerFiles::keep_last(int id, int keep, std::string& error) {
    const std::vector<std::string> extra = core::evicted_last(replays_of(id), keep);
    if (extra.empty()) return true;
    const std::optional<platform::Storage> folder = scenario_storage(id, false, error);
    if (!folder) return false;
    bool ok = true;
    for (const std::string& name : extra)
        ok = folder->remove(name, error) && ok;
    scan_scenario(id);
    return ok;
}

bool PlayerFiles::scenario_changed(const core::Profile& profile, int id,
                                   const core::MeasureOptions& old, std::string& error) {
    if (!replays_of(id).has_record(old)) return true;
    const std::string record = core::record_replay_name(old);
    const std::optional<platform::Storage> from = scenario_storage(id, false, error);
    if (!from || !storage_) return false;
    const std::vector<const core::Scenario*> scenarios = core::every_scenario(profile);
    const auto heir = std::ranges::find_if(scenarios, [&](const core::Scenario* s) {
        return s->id != id && core::plays_set(*s, old) && !replays_of(s->id).has_record(old);
    });
    bool ok = false;
    if (heir != scenarios.end()) {
        if (const auto to = scenario_storage((*heir)->id, true, error))
            ok = move_file(*from, record, *to, record, error);
        scan_scenario((*heir)->id);
    } else if (const auto to =
                   platform::Storage::open(storage_->path(core::kReplayFolder), error)) {
        const std::string name = core::replay_file_name(number_, old);
        ok = move_file(*from, record, *to, name, error);
        if (ok) replays_.insert(name);
    }
    scan_scenario(id);
    return ok;
}

bool PlayerFiles::delete_scenario(int id, std::string& error) {
    const std::optional<platform::Storage> folder = scenario_storage(id, false, error);
    shelf_.erase(id);
    scenario_texts_.erase(id);
    scenario_locked_.erase(id);
    if (!folder || !storage_) return true;
    const std::optional<std::vector<std::string>> names = folder->files(error);
    if (!names) return false;
    bool ok = true;
    for (const std::string& name : *names)
        ok = folder->remove(name, error) && ok;
    return ok && storage_->remove(core::scenario_folder(number_, id), error);
}

bool PlayerFiles::save_replay(const core::Replay& replay, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    if (history_locked_) {
        error = core::tr("история не прочитана");
        return false;
    }
    const std::optional<platform::Storage> folder =
        platform::Storage::open(storage_->path(core::kReplayFolder), error);
    const std::string name = core::replay_file_name(number_, replay.run.summary.options);
    if (!folder || !folder->write(name, core::write_replay(replay, platform::kNewline), error))
        return false;
    replays_.insert(name);
    return true;
}

std::optional<core::Replay> PlayerFiles::load_replay(const core::MeasureOptions& options,
                                                     std::string& error) const {
    const std::string name = core::replay_file_name(number_, options);
    if (!storage_ || !replays_.contains(name)) {
        error = core::tr("Реплея нет: он пишется при новом рекорде сценария");
        return std::nullopt;
    }
    const platform::Storage folder(storage_->path(core::kReplayFolder) + "/");
    const std::optional<std::string> text = folder.read(name);
    if (!text) {
        error = core::tr("Реплей сценария не читается");
        return std::nullopt;
    }
    std::optional<core::Replay> replay = core::read_replay(*text);
    if (!replay) error = core::tr("Реплей сценария повреждён");
    return replay;
}

bool PlayerFiles::has_replay(const core::MeasureOptions& options) const {
    return replays_.contains(core::replay_file_name(number_, options));
}

bool PlayerFiles::save(const core::Profile& profile, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    if (profile_locked_) {
        error = core::tr("файл профиля не прочитан");
        return false;
    }
    // Сперва файлы сценариев (D-97): не записались — профиль не пишется, и
    // список не сошлётся на сценарий без файла.
    return write_scenarios(profile, error) &&
           storage_->write(core::profile_file_name(number_),
                           core::write_profile(profile, platform::kNewline), error) &&
           remember(error);
}

bool PlayerFiles::write_scenarios(const core::Profile& profile, std::string& error) {
    for (const core::Scenario& s : profile.scenarios) {
        if (s.id <= 0 || scenario_locked_.contains(s.id)) continue;
        std::string text = core::write_scenario_code(s.name, s.stages, s.about, platform::kNewline);
        if (const auto it = scenario_texts_.find(s.id);
            it != scenario_texts_.end() && it->second == text)
            continue;
        const std::optional<platform::Storage> folder = scenario_storage(s.id, true, error);
        if (!folder || !folder->write(core::kScenarioFileName, text, error)) return false;
        scenario_texts_[s.id] = std::move(text);
    }
    return true;
}

bool PlayerFiles::settle_scenarios(core::Profile& profile, std::vector<std::string>& messages) {
    scenario_texts_.clear();
    scenario_locked_.clear();
    if (!storage_) return false;
    const platform::Storage& storage = *storage_;
    bool changed = false;
    std::vector<int> missing;
    std::vector<core::Scenario> kept;
    for (core::Scenario& s : profile.scenarios) {
        const std::string file =
            std::format("{}/{}", core::scenario_folder(number_, s.id), core::kScenarioFileName);
        const std::optional<std::string> text = storage.read(file);
        std::vector<std::string> reset;
        if (!text && storage.exists(file)) {
            // Есть, но не читается: сценарий по умолчанию, файл не трогать.
            (void)core::settle_scenario(s, "", reset);
            scenario_locked_.insert(s.id);
            messages.push_back(
                core::trf("Файл сценария №{} не читается — он не перезаписывается", s.id));
            kept.push_back(std::move(s));
            continue;
        }
        const std::optional<std::string_view> view =
            text ? std::optional<std::string_view>(*text) : std::nullopt;
        switch (core::settle_scenario(s, view, reset)) {
            case core::ScenarioSource::File:
                if (reset.empty()) {
                    scenario_texts_[s.id] = text.value_or(std::string{});
                } else {
                    messages.push_back(core::trf("Сценарий «{}»: неверных значений сброшено — {}",
                                                 core::scenario_title(s), reset.size()));
                    changed = true;
                }
                break;
            case core::ScenarioSource::Broken: {
                // Без копии испорченный файл не сбрасывается, как профиль.
                std::string error;
                const std::optional<platform::Storage> folder = scenario_storage(s.id, true, error);
                if (folder &&
                    folder->write(core::kScenarioBackupName, text.value_or(std::string{}), error)) {
                    messages.push_back(
                        core::trf("Сценарий №{} не читается: сброшен, копия сохранена", s.id));
                    changed = true;
                } else {
                    scenario_locked_.insert(s.id);
                    messages.push_back(core::trf(
                        "Копия файла сценария №{} не записана: {} — он не перезаписывается", s.id,
                        error));
                }
                break;
            }
            case core::ScenarioSource::Missing:
                messages.push_back(
                    core::trf("Файла сценария №{} нет — сценарий убран из списка", s.id));
                missing.push_back(s.id);
                changed = true;
                continue;
        }
        kept.push_back(std::move(s));
    }
    for (std::size_t i = 0; i < kept.size(); ++i)
        if (kept[i].name.empty())
            kept[i].name = core::unique_name(kept, core::kCustomScenarioName, static_cast<int>(i));
    profile.scenarios = std::move(kept);
    // Убранный — и не закреплён (D-109): выбранный — тот же.
    for (const int id : missing)
        core::unpin(profile, id);
    return changed;
}

bool PlayerFiles::write_state(const core::AppState& state, std::string& error) {
    if (!home_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    if (state == remembered_ && home_->exists(core::app_state_file_name())) return true;
    if (!home_->write(core::app_state_file_name(), core::write_app_state(state, platform::kNewline),
                      error))
        return false;
    remembered_ = state;
    return true;
}

bool PlayerFiles::remember(std::string& error) {
    // Окно — как записано: его пишет закрытие программы (D-53).
    core::AppState state = remembered_;
    state.last_profile = number_;
    state.data_dir = data_dir_;
    return write_state(state, error);
}

bool PlayerFiles::save_language(core::Lang language, std::string& error) {
    core::AppState state = remembered_;
    state.language = language;
    return write_state(state, error);
}

std::optional<core::HardwareSet> PlayerFiles::current_hardware() const {
    const int n = remembered_.hardware_selected;
    if (n < 1 || n > static_cast<int>(remembered_.hardware.size())) return std::nullopt;
    return remembered_.hardware.at(static_cast<std::size_t>(n - 1));
}

bool PlayerFiles::next_hardware(std::string& error) {
    core::AppState state = remembered_;
    const int count = static_cast<int>(state.hardware.size());
    state.hardware_selected = count == 0 ? 0 : (state.hardware_selected + 1) % (count + 1);
    return write_state(state, error);
}

bool PlayerFiles::add_hardware(const core::HardwareSet& set, std::string& error) {
    core::AppState state = remembered_;
    if (static_cast<int>(state.hardware.size()) >= core::kMaxHardwareSets)
        state.hardware.erase(state.hardware.begin());
    state.hardware.push_back(set);
    state.hardware_selected = static_cast<int>(state.hardware.size());
    return write_state(state, error);
}

bool PlayerFiles::save_ai(const core::AiSettings& ai, std::string& error) {
    // Прочие поля aim_trainer.ini — как записаны, а не по умолчанию.
    if (!state_read_) read_state();
    core::AppState state = remembered_;
    state.ai = ai;
    return write_state(state, error);
}

bool PlayerFiles::save_dock(const core::DockLayout& layout, std::string& error) {
    if (!state_read_) read_state();
    core::AppState state = remembered_;
    state.dock = layout;
    return write_state(state, error);
}

bool PlayerFiles::save_window(const core::WindowState& window, std::string& error) {
    core::AppState state = remembered_;
    state.window = window;
    return write_state(state, error);
}

std::string PlayerFiles::history_file_name() const {
    return core::runs_file_name(number_);
}

bool PlayerFiles::log_run(const core::RunRecord& run, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    if (history_locked_) {
        error = core::tr("история не прочитана");
        return false;
    }
    const std::string name = history_file_name();
    std::string text;
    if (!storage_->exists(name)) {
        text += core::runs_file_header(platform::kNewline);
    } else if (!storage_->ends_with_newline(name)) {
        // Прошлое дописывание оборвалось или файл правили руками: строка
        // замера — не в хвост чужой, а с новой.
        text += platform::kNewline;
    }
    text += core::run_line(run);
    text += platform::kNewline;
    return storage_->append(name, text, error);
}

void PlayerFiles::read_health(core::Profile& profile, std::vector<std::string>& messages) {
    health_locked_ = false;
    if (!storage_) return;
    const std::string name = core::health_file_name(number_);
    const std::optional<std::string> text = storage_->read(name);
    if (!text) {
        // Есть, но не читается: дописанная сессия легла бы в хвост файла,
        // которого программа не видит.
        health_locked_ = storage_->exists(name);
        if (health_locked_)
            messages.push_back(core::trf(
                "Файл здоровья профиля {} не читается — замеры здоровья не записываются", number_));
        return;
    }
    core::HealthFile file = core::read_health(*text);
    if (!file.known) {
        health_locked_ = !set_aside(name, *text, messages);
        return;
    }
    profile.health = std::move(file.sessions);
    if (file.skipped > 0)
        messages.push_back(core::trf("Файл здоровья профиля {}: испорченных сессий пропущено — {}",
                                     number_, file.skipped));
}

bool PlayerFiles::set_aside(const std::string& name, std::string_view text,
                            std::vector<std::string>& messages) {
    if (!storage_) return false;
    std::string error;
    const std::string old = core::old_file_name(name);
    if (storage_->write(old, text, error) && storage_->remove(name, error)) {
        messages.push_back(core::trf("{} — другой версии: отложен в {}, начат новый", name, old));
        return true;
    }
    messages.push_back(core::trf(
        "{} — другой версии, копия не записана: {} — он не перезаписывается", name, error));
    return false;
}

void PlayerFiles::read_scenario_runs(core::Profile& profile, std::vector<std::string>& messages) {
    totals_locked_ = false;
    if (!storage_) return;
    const std::string name = core::scenario_runs_file_name(number_);
    const std::optional<std::string> text = storage_->read(name);
    if (!text) {
        // Есть, но не читается: рекорд сценария без прежних итогов — ложный.
        totals_locked_ = storage_->exists(name);
        if (totals_locked_)
            messages.push_back(core::trf(
                "Итоги сценариев профиля {} не читаются — итоги не записываются", number_));
        return;
    }
    if (!core::current_version(*text, core::kScenarioRunsVersionLine)) {
        totals_locked_ = !set_aside(name, *text, messages);
        return;
    }
    std::size_t skipped = 0;
    profile.scenario_runs = core::read_scenario_runs(*text, &skipped);
    if (skipped > 0)
        messages.push_back(core::trf("Итоги сценариев профиля {}: испорченных строк пропущено — {}",
                                     number_, skipped));
}

bool PlayerFiles::log_scenario_run(const core::ScenarioTotal& total, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    if (totals_locked_) {
        error = core::tr("итоги сценариев не прочитаны");
        return false;
    }
    const std::string name = core::scenario_runs_file_name(number_);
    std::string text;
    if (!storage_->exists(name)) {
        text += core::scenario_runs_header(platform::kNewline);
    } else if (!storage_->ends_with_newline(name)) {
        text += platform::kNewline;
    }
    text += core::scenario_run_line(total);
    text += platform::kNewline;
    return storage_->append(name, text, error);
}

bool PlayerFiles::log_health(const core::HealthSession& session, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    if (health_locked_) {
        error = core::tr("файл здоровья не прочитан");
        return false;
    }
    const std::string name = core::health_file_name(number_);
    std::string text;
    if (!storage_->exists(name)) {
        text += core::health_file_header(platform::kNewline);
    } else if (!storage_->ends_with_newline(name)) {
        text += platform::kNewline;
    }
    text += core::health_session_text(session, platform::kNewline);
    return storage_->append(name, text, error);
}

bool PlayerFiles::export_scenario(const core::Scenario& scenario, const core::LocalTime& when,
                                  std::string& file_name, std::string& error) {
    if (!storage_) {
        error = core::tr("нет папки игрока");
        return false;
    }
    file_name = core::scenario_export_name(scenario.id, when);
    return storage_->write(
        file_name,
        core::write_scenario_code(core::scenario_title(scenario), scenario.stages, scenario.about,
                                  platform::kNewline),
        error);
}

std::optional<core::ScenarioCode> PlayerFiles::read_import(const std::string& path,
                                                           std::string& error) {
    // Путь из диалога — папка и имя: читает Storage, как прочие файлы.
    const std::size_t slash = path.find_last_of("/\\");
    const std::string dir = slash == std::string::npos ? std::string(".") : path.substr(0, slash);
    const std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
    const std::optional<std::string> text = platform::Storage(dir + "/").read(name);
    if (!text) {
        error = core::trf("{} не читается", name);
        return std::nullopt;
    }
    // Файл с диска — мягко, как свой (D-111): не то значение — по умолчанию.
    core::ScenarioCode code = core::read_scenario_code(*text, core::CodeMode::Lenient);
    if (!code.ok) {
        const core::CodePlace at = code.error ? code.error->place : core::CodePlace{};
        error = core::trf("{} — не код сценария этой версии: строка {}, столбец {}: {}", name,
                          at.line, at.column, code.error ? code.error->message : std::string{});
        return std::nullopt;
    }
    return code;
}

bool PlayerFiles::export_history(const core::LocalTime& when, std::string& file_name,
                                 std::string& error) {
    const std::optional<std::string> history =
        storage_ ? storage_->read(history_file_name()) : std::nullopt;
    if (!history || !storage_) {
        error = core::tr("нет данных для экспорта");
        return false;
    }
    file_name = core::export_file_name(number_, when);
    return storage_->write(file_name, *history, error);
}

std::optional<core::Profile> PlayerFiles::change_folder(const std::string& dir,
                                                        const core::LocalTime& when,
                                                        std::vector<std::string>& messages) {
    std::string problem;
    std::optional<platform::Storage> target = platform::Storage::open(dir, problem);
    if (!target || !target->writable(problem)) {
        messages.push_back(core::trf("Папка {} не подходит: {}", dir, problem));
        return std::nullopt;
    }
    if (storage_ && target->same_dir(*storage_)) {
        messages.emplace_back(core::tr("Эта папка уже — папка сохранений"));
        return std::nullopt;
    }
    if (storage_ && !copy_saves(*storage_, *target, when, messages)) return std::nullopt;
    // Вернулся в папку по умолчанию — в aim_trainer.ini ей строка не нужна.
    data_dir_ = home_ && target->same_dir(*home_) ? std::string{} : dir;
    storage_ = std::move(target);
    return open(number_, messages);
}

bool PlayerFiles::copy_saves(const platform::Storage& from, const platform::Storage& target,
                             const core::LocalTime& when, std::vector<std::string>& messages) {
    // Копия, не перенос: прежняя папка остаётся как была (D-33). Файл с тем
    // же именем в новой папке не теряется — сперва его копия в backup_… (D-35).
    std::optional<platform::Storage> backup;
    std::string backup_name;
    int copied = 0;
    // Файлы src, которые wanted, — в dst; sub — подпапка (реплеи), та же и
    // в backup_….
    const auto copy_folder = [&](const platform::Storage& src, const platform::Storage& dst,
                                 bool (*wanted)(std::string_view), std::string_view sub) {
        std::string error;
        // Список не прочитан — не «0 файлов»: иначе новая папка без
        // сохранений выглядела бы потерей прогресса.
        const std::optional<std::vector<std::string>> names = src.files(error);
        if (!names) {
            messages.push_back(
                core::trf("Папка сохранений не читается: {} — папка прежняя", error));
            return false;
        }
        for (const std::string& name : *names) {
            if (!wanted(name)) continue;
            const std::optional<std::string> data = src.read(name);
            if (!data) {
                messages.push_back(core::trf("Файл {} не читается — папка прежняя", name));
                return false;
            }
            const std::optional<std::string> there = dst.read(name);
            if (!there && dst.exists(name)) {
                // Без копии в backup_… его не заменить (D-35).
                messages.push_back(
                    core::trf("Файл {} новой папки не читается — папка прежняя", name));
                return false;
            }
            if (there == data) continue;  // уже такой же
            if (there) {
                if (!backup) backup = backup_folder(target, when, backup_name, error);
                std::optional<platform::Storage> keep = backup;
                if (keep && !sub.empty()) keep = platform::Storage::open(keep->path(sub), error);
                if (!keep || !keep->write(name, *there, error)) {
                    messages.push_back(core::trf(
                        "Копия файла {} новой папки не записана: {} — папка прежняя", name, error));
                    return false;
                }
            }
            if (!dst.write(name, *data, error)) {
                messages.push_back(
                    core::trf("Файл {} не скопирован: {} — папка прежняя", name, error));
                return false;
            }
            ++copied;
        }
        return true;
    };
    if (!copy_folder(from, target, core::is_player_file, {})) return false;
    // Реплеи (D-39) и темы (D-44) — в своих подпапках; нет подпапки —
    // копировать нечего.
    const std::array<std::pair<std::string_view, bool (*)(std::string_view)>, 2> kSubfolders{{
        {core::kReplayFolder, core::is_replay_file},
        {core::kThemeFolder, core::is_theme_file},
    }};
    for (const auto& [sub, wanted] : kSubfolders) {
        if (!from.exists(sub)) continue;
        std::string error;
        const platform::Storage from_sub(from.path(sub) + "/");
        const std::optional<platform::Storage> to_sub =
            platform::Storage::open(target.path(sub), error);
        if (!to_sub) {
            messages.push_back(core::trf("Папка {} не создана: {} — папка прежняя", sub, error));
            return false;
        }
        if (!copy_folder(from_sub, *to_sub, wanted, sub)) return false;
    }
    // Каталоги реплеев сценариев всех профилей (D-87):
    // scenarios/profileN/<номер>/.
    if (from.exists(core::kScenarioFolder)) {
        std::string error;
        const platform::Storage root(from.path(core::kScenarioFolder) + "/");
        const std::optional<std::vector<std::string>> profiles = root.folders(error);
        if (!profiles) {
            messages.push_back(
                core::trf("Папка сохранений не читается: {} — папка прежняя", error));
            return false;
        }
        for (const std::string& profile : *profiles) {
            const platform::Storage profile_dir(root.path(profile) + "/");
            const std::optional<std::vector<std::string>> ids = profile_dir.folders(error);
            if (!ids) {
                messages.push_back(
                    core::trf("Папка сохранений не читается: {} — папка прежняя", error));
                return false;
            }
            for (const std::string& id : *ids) {
                const std::string sub = std::format("{}/{}/{}", core::kScenarioFolder, profile, id);
                const platform::Storage src(from.path(sub) + "/");
                const std::optional<platform::Storage> dst =
                    platform::Storage::open(target.path(sub), error);
                if (!dst) {
                    messages.push_back(
                        core::trf("Папка {} не создана: {} — папка прежняя", sub, error));
                    return false;
                }
                if (!copy_folder(src, *dst, core::is_scenario_file, sub)) return false;
            }
        }
    }
    // Два уведомления, а не одно: длинная строка шире окна.
    messages.push_back(core::trf("Папка сохранений сменилась, файлов скопировано: {}", copied));
    if (backup) messages.push_back(core::trf("Прежние файлы этой папки — в {}", backup_name));
    return true;
}

std::optional<platform::Storage> PlayerFiles::backup_folder(const platform::Storage& target,
                                                            const core::LocalTime& when,
                                                            std::string& name, std::string& error) {
    for (int attempt = 1; attempt <= 99; ++attempt) {
        name = core::backup_folder_name(when, attempt);
        if (target.exists(name)) continue;
        return platform::Storage::open(target.path(name), error);
    }
    error = core::tr("все имена backup_… заняты");
    return std::nullopt;
}

}  // namespace aim::app
