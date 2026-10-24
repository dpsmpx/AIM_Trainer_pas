#pragma once

// Кадры записи игры (D-99): ffmpeg игрока процессом SDL. Вывод ffmpeg — в
// файл временной папки, окно каждый кадр спрашивает, кончился ли процесс:
// без потоков и без переполненного канала. На Windows процесс фоновый — без
// окна консоли, но и без кода выхода (§10): итог судится по выводу и
// файлам. Команды — core/video.h.

#include <SDL3/SDL.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/video.h"
#include "platform/storage.h"

namespace aim::platform {

/// Ждать ffmpeg — не дольше, с: дольше — завис, процесс убивается.
inline constexpr double kFfmpegTimeoutS = 60.0;

/// Один процесс ffmpeg: вывод (stdout и stderr) — в файл.
class FfmpegRun {
public:
    /// Запустить args (args[0] — путь к ffmpeg или имя в PATH), вывод — в
    /// log_path. Не запустился — сразу done() и error().
    FfmpegRun(const std::vector<std::string>& args, std::string log_path,
              double timeout_s = kFfmpegTimeoutS);
    /// Не кончился — убить и дождаться.
    ~FfmpegRun();
    FfmpegRun(const FfmpegRun&) = delete;
    FfmpegRun& operator=(const FfmpegRun&) = delete;
    FfmpegRun(FfmpegRun&&) = delete;
    FfmpegRun& operator=(FfmpegRun&&) = delete;

    /// Кончился, убит по времени или не запустился; спрашивать каждый кадр.
    bool done();
    /// Не запустился или убит — почему, игроку; иначе пусто.
    [[nodiscard]] const std::string& error() const { return error_; }
    /// Вывод ffmpeg после done().
    [[nodiscard]] std::string output() const;

private:
    void finish();

    SDL_Process* process_ = nullptr;
    std::string log_path_;
    std::string error_;
    std::uint64_t deadline_ns_ = 0;
};

/// Временная папка кадров: создаётся пустой (остатки упавшей программы —
/// удаляются), удаляется деструктором со всеми файлами.
class TempFolder {
public:
    /// Папка name в parent. Не создаётся — пусто и problem.
    static std::optional<TempFolder> create(const std::string& parent, std::string_view name,
                                            std::string& problem);
    ~TempFolder();
    TempFolder(const TempFolder&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;
    TempFolder(TempFolder&& other) noexcept;
    /// Своя папка удаляется, папка other — теперь эта.
    TempFolder& operator=(TempFolder&& other) noexcept;

    [[nodiscard]] const Storage& files() const { return storage_; }
    /// Удалить файлы, имя которых начинается с prefix.
    void clear(std::string_view prefix = {}) const;

private:
    explicit TempFolder(Storage storage) : storage_(std::move(storage)) {}
    void remove_all() noexcept;

    Storage storage_;
    bool owned_ = true;  ///< папка — этого объекта, не перенесена в другой
};

/// Системная папка временных файлов; не узнать — пусто.
std::string system_temp_dir();

/// Итог задачи ffmpeg.
struct VideoResult {
    bool ok = false;
    std::string error;                ///< не ok — почему, игроку
    std::string version;              ///< Check: версия ffmpeg
    double duration_s = 0.0;          ///< Probe
    std::string thumb_bmp;            ///< Thumb: кадр шкалы, BMP
    std::vector<std::string> frames;  ///< Frames: кадры отрезка, JPEG
};

/// Задача над записью: проверить ffmpeg, узнать длительность, кадр для
/// шкалы, кадры отрезка. Файлы задачи — в папке folder под своими именами:
/// задачи разных видов идут вместе, одного вида — по одной (прежнюю —
/// убрать до того, как создать новую).
class VideoTask {
public:
    enum class Kind : std::uint8_t { Check, Probe, Thumb, Frames };

    /// ffmpeg запускается и отвечает как ffmpeg.
    static VideoTask check(std::string_view ffmpeg, const TempFolder& folder);
    /// Длительность записи file.
    static VideoTask probe(std::string_view ffmpeg, std::string_view file,
                           const TempFolder& folder);
    /// Кадр записи в момент at_s для шкалы.
    static VideoTask thumb(std::string_view ffmpeg, std::string_view file, double at_s,
                           const TempFolder& folder);
    /// Кадры отрезка clip.
    static VideoTask frames(std::string_view ffmpeg, std::string_view file, const core::Clip& clip,
                            const TempFolder& folder);

    /// Готово; спрашивать каждый кадр. Итог — result() один раз после.
    bool done();
    [[nodiscard]] VideoResult result() const;
    [[nodiscard]] Kind kind() const { return kind_; }

private:
    VideoTask(Kind kind, const TempFolder& folder, const std::vector<std::string>& args);

    Kind kind_;
    Storage files_;
    std::string ffmpeg_;
    std::unique_ptr<FfmpegRun> run_;
};

}  // namespace aim::platform
