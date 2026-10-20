#include "app/player_files.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <format>
#include <string_view>
#include <utility>

#include "core/lang.h"
#include "core/profile_file.h"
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
        // У нового профиля сразу появляется файл по умолчанию.
        save_or_say(profile);
    } else {
        core::LoadedProfile loaded = core::read_profile(*text);
        profile = std::move(loaded.profile);
        if (loaded.corrupt) {
            // Без копии испорченный файл не сбрасывается: его ещё можно спасти.
            if (storage_->write(core::corrupt_backup_file_name(number_), *text, error)) {
                messages.push_back(
                    core::trf("Профиль {} не читается: сброшен, копия сохранена", number_));
                save_or_say(profile);
            } else {
                profile_locked_ = true;
                messages.push_back(core::trf(
                    "Копия повреждённого профиля не записана: {} — он не перезаписывается", error));
            }
        } else if (!loaded.reset_fields.empty()) {
            messages.push_back(core::trf("Профиль {}: неверных значений сброшено — {}", number_,
                                         loaded.reset_fields.size()));
            save_or_say(profile);
        } else if (!remember(error)) {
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
    } else if (runs) {
        // История версии 1 — заголовок версии 2: новые строки — с полем
        // замера (D-52), прежние — как были.
        if (const std::optional<std::string> up =
                core::upgrade_runs_header(*runs, platform::kNewline);
            up && !storage_->write(history_file_name(), *up, error)) {
            messages.push_back(core::trf("Заголовок истории не обновлён: {}", error));
        }
        std::size_t skipped = 0;
        profile.runs = core::read_runs(*runs, &skipped);
        if (skipped > 0)
            messages.push_back(core::trf("История профиля {}: испорченных строк пропущено — {}",
                                         number_, skipped));
    }
    scan_replays();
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

void PlayerFiles::scan_replays() {
    replays_.clear();
    if (!storage_ || !storage_->exists(core::kReplayFolder)) return;
    // Папка не читается — реплеев как будто нет: щелчок по набору скажет,
    // что файла нет.
    std::string error;
    const platform::Storage folder(storage_->path(core::kReplayFolder) + "/");
    if (const std::optional<std::vector<std::string>> names = folder.files(error))
        replays_.insert(names->begin(), names->end());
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
    return storage_->write(core::profile_file_name(number_),
                           core::write_profile(profile, platform::kNewline), error) &&
           remember(error);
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
