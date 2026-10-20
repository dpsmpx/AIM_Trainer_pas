#pragma once

// Файлы игрока программы: профиль, история замеров, экспорт, реплеи, темы,
// последний профиль и папка сохранений (D-30, D-33, D-38, D-39, D-44) —
// текст из core/profile_file.h, core/runs.h, core/replay.h и core/theme.h,
// файлы —
// platform/storage.h. Ошибки записи не молчат (AUD-17): каждая — строка для
// уведомления игроку.
//
// Папок две: по умолчанию — там aim_trainer.ini (последний профиль и
// выбранная папка), и папка сохранений — там файлы игрока; пока игрок не
// выбрал другую, это одна папка.

#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/profile.h"
#include "core/profile_file.h"
#include "core/replay.h"
#include "core/runs.h"
#include "platform/storage.h"

namespace aim::app {

/// Местные дата и время сейчас — для строки истории и имени экспорта.
core::LocalTime local_now();

class PlayerFiles {
public:
    /// home — папка по умолчанию; нет папки — профиль только в памяти, о чём
    /// скажет первое сообщение load.
    explicit PlayerFiles(std::optional<platform::Storage> home, std::string problem = {});

    /// Прочитать aim_trainer.ini (папка, окно, язык) — до load, когда язык
    /// нужен раньше уведомлений загрузки (D-54); load читает его сам, если
    /// не прочитан.
    void read_state();
    /// Папка сохранений из aim_trainer.ini и профиль, открытый последним
    /// (AUD-21). Выбранная папка недоступна — папка по умолчанию и сообщение.
    core::Profile load(std::vector<std::string>& messages);
    /// Профиль number (1…kProfileCount) с историей замеров: он же —
    /// последний открытый. Нет файла — профиль по умолчанию и записать его;
    /// файл есть, но не читается, — по умолчанию, файл не перезаписывается;
    /// история не читается — замеры и реплеи не пишутся;
    /// файл не этого формата — копия profileN_corrupt_backup.txt и то же
    /// (копия не записалась — файл не перезаписывается);
    /// поля вне смысла — сброшены и записаны (AUD-07); испорченные строки
    /// истории — пропущены. messages — что сказать игроку.
    core::Profile open(int number, std::vector<std::string>& messages);

    /// Записать профиль без истории (и номер последнего). false — error для
    /// уведомления.
    bool save(const core::Profile& profile, std::string& error);
    /// Дописать замер в историю (строка версии и заголовок — если файла ещё
    /// нет).
    bool log_run(const core::RunRecord& run, std::string& error);
    /// Имя файла истории профиля.
    [[nodiscard]] std::string history_file_name() const;

    /// Реплей лучшего замера набора (D-39) — в replays/ папки сохранений;
    /// прежний реплей набора заменяется.
    bool save_replay(const core::Replay& replay, std::string& error);
    /// Реплей набора options у профиля; нет или не читается — пусто и error.
    [[nodiscard]] std::optional<core::Replay> load_replay(const core::MeasureOptions& options,
                                                          std::string& error) const;
    /// У набора options профиля есть реплей.
    [[nodiscard]] bool has_replay(const core::MeasureOptions& options) const;

    /// Темы игрока (D-44): ИМЯ из themes/ИМЯ.ini папки сохранений, по
    /// алфавиту.
    [[nodiscard]] const std::vector<std::string>& themes() const { return themes_; }
    /// Текст темы игрока name; нет файла — пусто.
    [[nodiscard]] std::optional<std::string> read_theme(std::string_view name) const;
    /// Записать тему игрока name текстом text (редактор темы, D-51): прежний
    /// файл с другим текстом — копией ИМЯ.ini.bak, пояснения игрока не
    /// пропадают. false — error для уведомления.
    bool save_theme(std::string_view name, std::string_view text, std::string& error);

    /// «Экспорт в CSV»: копия истории — export_profileN_ГГГГММДД.csv в папке
    /// сохранений (D-33). Истории нет — false и error «нет данных».
    bool export_history(const core::LocalTime& when, std::string& file_name, std::string& error);

    /// Сменить папку сохранений на dir (D-33, D-35): файлы игрока прежней
    /// папки, её реплеи и темы копируются в новую; файл новой папки с тем же именем и другим
    /// содержимым сперва уходит в её подпапку backup_ГГГГММДД_ЧЧММ (when).
    /// Прежняя папка не трогается. Удалось — профиль текущего номера из новой
    /// папки; нет — пусто, папка прежняя. messages — что сказать игроку.
    std::optional<core::Profile> change_folder(const std::string& dir, const core::LocalTime& when,
                                               std::vector<std::string>& messages);

    /// Окно при прошлом закрытии (D-53); не записано — пусто.
    [[nodiscard]] const std::optional<core::WindowState>& window() const {
        return remembered_.window;
    }
    /// Записать окно в aim_trainer.ini (при закрытии программы); не
    /// изменилось — не писать. false — error для журнала.
    bool save_window(const core::WindowState& window, std::string& error);
    /// Язык интерфейса (D-54); не записан — пусто: язык системы.
    [[nodiscard]] std::optional<core::Lang> language() const { return remembered_.language; }
    /// Записать язык в aim_trainer.ini; не изменился — не писать.
    bool save_language(core::Lang language, std::string& error);
    /// Наборы оборудования компьютера (D-89).
    [[nodiscard]] const std::vector<core::HardwareSet>& hardware() const {
        return remembered_.hardware;
    }
    /// Выбранный набор; без поправки — пусто.
    [[nodiscard]] std::optional<core::HardwareSet> current_hardware() const;
    /// Следующий набор по кругу, после последнего — без поправки; записать.
    bool next_hardware(std::string& error);
    /// Новый набор — в конец, и он выбран (наборов уже kMaxHardwareSets —
    /// первый, самый старый, уходит); записать.
    bool add_hardware(const core::HardwareSet& set, std::string& error);

    [[nodiscard]] int profile_number() const { return number_; }
    [[nodiscard]] bool available() const { return storage_.has_value(); }
    /// Папка сохранений, с разделителем на конце; нет — пусто.
    [[nodiscard]] std::string folder() const;

private:
    /// Записать aim_trainer.ini, если номер профиля или папка изменились.
    bool remember(std::string& error);
    /// Записать state в aim_trainer.ini, если он отличается от записанного
    /// или файла нет.
    bool write_state(const core::AppState& state, std::string& error);
    /// Перечитать, какие реплеи и темы есть в папке сохранений.
    void scan_replays();
    void scan_themes();
    /// Файлы игрока из from — в target (change_folder).
    static bool copy_saves(const platform::Storage& from, const platform::Storage& target,
                           const core::LocalTime& when, std::vector<std::string>& messages);
    /// Свободная подпапка backup_… в target; name — её имя.
    static std::optional<platform::Storage> backup_folder(const platform::Storage& target,
                                                          const core::LocalTime& when,
                                                          std::string& name, std::string& error);

    std::optional<platform::Storage> home_;
    std::optional<platform::Storage> storage_;
    std::string problem_;
    int number_ = 1;
    core::AppState remembered_;  ///< что записано в aim_trainer.ini
    bool state_read_ = false;    ///< aim_trainer.ini прочитан
    std::string data_dir_;  ///< выбранная папка; пусто — по умолчанию
    bool profile_locked_ = false;  ///< файл профиля есть, но не прочитан: не писать
    bool history_locked_ = false;  ///< история есть, но не прочитана: ни замеров, ни реплеев
    std::set<std::string, std::less<>> replays_;  ///< файлы папки реплеев
    std::vector<std::string> themes_;
};

}  // namespace aim::app
