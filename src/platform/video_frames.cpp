#include "platform/video_frames.h"

#include <filesystem>
#include <format>
#include <system_error>
#include <utility>

#include "core/lang.h"

namespace aim::platform {

namespace {

constexpr double kNsPerS = 1e9;
constexpr std::string_view kThumbFile = "thumb.bmp";
constexpr std::string_view kFramePrefix = "frame_";

// Строка ffmpeg о вводе без вывода — так и задумано (core::probe_args).
constexpr std::string_view kNoOutput = "At least one output file must be specified";

// Последняя строка вывода ffmpeg, кроме «нет выходного файла», — обычно
// причина неудачи.
std::string problem_line(std::string_view output) {
    std::string last;
    std::size_t begin = 0;
    while (begin < output.size()) {
        std::size_t end = output.find_first_of("\r\n", begin);
        if (end == std::string_view::npos) end = output.size();
        const std::string_view line = output.substr(begin, end - begin);
        if (!line.empty() && line.find(kNoOutput) == std::string_view::npos) last = line;
        begin = end + 1;
    }
    return last;
}

std::string log_name(VideoTask::Kind kind) {
    switch (kind) {
        case VideoTask::Kind::Check: return "check.log";
        case VideoTask::Kind::Probe: return "probe.log";
        case VideoTask::Kind::Thumb: return "thumb.log";
        case VideoTask::Kind::Frames: return "frames.log";
    }
    return "ffmpeg.log";
}

std::string frame_name(int n) {
    return std::format("{}{:02}.jpg", kFramePrefix, n);
}

}  // namespace

FfmpegRun::FfmpegRun(const std::vector<std::string>& args, std::string log_path, double timeout_s)
    : log_path_(std::move(log_path)) {
    std::vector<const char*> argv;
    argv.reserve(args.size() + 1);
    for (const std::string& a : args)
        argv.push_back(a.c_str());
    argv.push_back(nullptr);
    // Вывод — в файл: ffmpeg пишет в stderr, и канал, который никто не
    // читает, остановил бы его (§10).
    SDL_IOStream* log = SDL_IOFromFile(log_path_.c_str(), "wb");
    if (log == nullptr) {
        error_ = core::trf("Не записать вывод ffmpeg: {}", SDL_GetError());
        return;
    }
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_ARGS_POINTER,
                           reinterpret_cast<void*>(argv.data()));
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_NULL);
    SDL_SetNumberProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_REDIRECT);
    SDL_SetPointerProperty(props, SDL_PROP_PROCESS_CREATE_STDOUT_POINTER, log);
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
#ifdef _WIN32
    // Без окна консоли: SDL ставит CREATE_NO_WINDOW только фоновому
    // процессу; код выхода у него всегда 0 (§10).
    SDL_SetBooleanProperty(props, SDL_PROP_PROCESS_CREATE_BACKGROUND_BOOLEAN, true);
#endif
    process_ = SDL_CreateProcessWithProperties(props);
    if (process_ == nullptr)
        error_ = core::trf(
            "ffmpeg не запустился: {}. Установите ffmpeg (ffmpeg.org) или укажите путь к нему "
            "в настройках нейросети",
            SDL_GetError());
    SDL_DestroyProperties(props);
    // У процесса — своя копия описателя файла.
    SDL_CloseIO(log);
    deadline_ns_ = SDL_GetTicksNS() + static_cast<std::uint64_t>(timeout_s * kNsPerS);
}

FfmpegRun::~FfmpegRun() {
    if (process_ == nullptr) return;
    if (!SDL_WaitProcess(process_, false, nullptr)) {
        SDL_KillProcess(process_, true);
        SDL_WaitProcess(process_, true, nullptr);
    }
    SDL_DestroyProcess(process_);
}

void FfmpegRun::finish() {
    SDL_DestroyProcess(process_);
    process_ = nullptr;
}

bool FfmpegRun::done() {
    if (process_ == nullptr) return true;
    if (SDL_WaitProcess(process_, false, nullptr)) {
        finish();
        return true;
    }
    if (SDL_GetTicksNS() < deadline_ns_) return false;
    SDL_KillProcess(process_, true);
    SDL_WaitProcess(process_, true, nullptr);
    finish();
    error_ = core::tr("ffmpeg не ответил вовремя — остановлен");
    return true;
}

std::string FfmpegRun::output() const {
    std::size_t size = 0;
    void* data = SDL_LoadFile(log_path_.c_str(), &size);
    if (data == nullptr) return {};
    std::string text(static_cast<const char*>(data), size);
    SDL_free(data);
    return text;
}

std::optional<TempFolder> TempFolder::create(const std::string& parent, std::string_view name,
                                             std::string& problem) {
    if (parent.empty()) {
        problem = core::tr("Нет папки временных файлов");
        return std::nullopt;
    }
    std::string dir = parent;
    if (!dir.ends_with('/') && !dir.ends_with('\\')) dir += '/';
    std::optional<Storage> storage = Storage::open(dir + std::string(name), problem);
    if (!storage) return std::nullopt;
    TempFolder folder(std::move(*storage));
    folder.clear();
    return folder;
}

TempFolder::TempFolder(TempFolder&& other) noexcept : storage_(std::move(other.storage_)) {
    other.owned_ = false;
}

TempFolder& TempFolder::operator=(TempFolder&& other) noexcept {
    if (this == &other) return *this;
    remove_all();
    storage_ = std::move(other.storage_);
    owned_ = std::exchange(other.owned_, false);
    return *this;
}

TempFolder::~TempFolder() {
    remove_all();
}

void TempFolder::remove_all() noexcept {
    if (!owned_) return;
    owned_ = false;
    clear();
    SDL_RemovePath(storage_.dir().c_str());
}

void TempFolder::clear(std::string_view prefix) const {
    std::string error;
    const auto names = storage_.files(error);
    if (!names) return;
    for (const std::string& name : *names)
        if (name.starts_with(prefix)) storage_.remove(name, error);
}

std::string system_temp_dir() {
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::temp_directory_path(ec);
    if (ec) return {};
    const std::u8string text = dir.u8string();
    return {text.begin(), text.end()};
}

VideoTask::VideoTask(Kind kind, const TempFolder& folder, const std::vector<std::string>& args)
    : kind_(kind), files_(folder.files()), ffmpeg_(args.front()) {
    run_ = std::make_unique<FfmpegRun>(args, files_.path(log_name(kind)));
}

VideoTask VideoTask::check(std::string_view ffmpeg, const TempFolder& folder) {
    return {Kind::Check, folder, {std::string(ffmpeg), "-hide_banner", "-nostdin", "-version"}};
}

VideoTask VideoTask::probe(std::string_view ffmpeg, std::string_view file,
                           const TempFolder& folder) {
    return {Kind::Probe, folder, core::probe_args(ffmpeg, file)};
}

VideoTask VideoTask::thumb(std::string_view ffmpeg, std::string_view file, double at_s,
                           const TempFolder& folder) {
    // Прежний кадр — не за новый, если ffmpeg ничего не запишет.
    folder.clear(kThumbFile);
    return {Kind::Thumb, folder,
            core::thumb_args(ffmpeg, file, at_s, folder.files().path(kThumbFile))};
}

VideoTask VideoTask::frames(std::string_view ffmpeg, std::string_view file, const core::Clip& clip,
                            const TempFolder& folder) {
    folder.clear(kFramePrefix);
    const std::string pattern = folder.files().path(std::string(kFramePrefix) + "%02d.jpg");
    return {Kind::Frames, folder, core::frames_args(ffmpeg, file, clip, pattern)};
}

bool VideoTask::done() {
    return run_->done();
}

VideoResult VideoTask::result() const {
    VideoResult r;
    if (!run_->error().empty()) {
        r.error = run_->error();
        return r;
    }
    const std::string output = run_->output();
    std::string problem = problem_line(output);
    if (problem.empty()) problem = core::tr("ffmpeg ничего не сообщил");
    std::string error;
    switch (kind_) {
        case Kind::Check:
            r.ok = core::is_ffmpeg_version(output);
            r.version = core::ffmpeg_version(output);
            if (!r.ok) r.error = core::trf("Это не ffmpeg: {}", ffmpeg_);
            break;
        case Kind::Probe:
            if (const std::optional<double> d = core::parse_duration(output); d && *d > 0.0) {
                r.ok = true;
                r.duration_s = *d;
            } else {
                r.error = core::trf("ffmpeg не прочёл запись: {}", problem);
            }
            break;
        case Kind::Thumb:
            if (std::optional<std::string> bmp = files_.read(kThumbFile)) {
                r.ok = true;
                r.thumb_bmp = std::move(*bmp);
                files_.remove(kThumbFile, error);
            } else {
                r.error = core::trf("Кадр не получен: {}", problem);
            }
            break;
        case Kind::Frames:
            for (int n = 1; n <= core::kMaxVideoFrames; ++n) {
                std::optional<std::string> jpeg = files_.read(frame_name(n));
                if (!jpeg) break;
                r.frames.push_back(std::move(*jpeg));
                files_.remove(frame_name(n), error);
            }
            r.ok = !r.frames.empty();
            if (!r.ok) r.error = core::trf("Кадры не получены: {}", problem);
            break;
    }
    return r;
}

}  // namespace aim::platform
