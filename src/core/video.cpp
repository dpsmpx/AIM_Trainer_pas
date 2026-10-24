#include "core/video.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <system_error>

namespace aim::core {

namespace {

// Число в аргументе ffmpeg: секунды с миллисекундами, без локали.
std::string seconds_arg(double s) {
    return std::format("{:.3f}", s);
}

// Файл записи — как «file:путь»: ffmpeg не примет его ни за ключ, ни за
// адрес сети.
std::string input_arg(std::string_view file) {
    return "file:" + std::string(file);
}

// Начало у всех команд: без заставки, без чтения клавиатуры, вход — только
// файл (протоколы сети запрещены). quiet — в выводе только ошибки.
std::vector<std::string> head(std::string_view ffmpeg, std::string_view file, bool quiet,
                              std::optional<double> seek_s, std::optional<double> length_s) {
    std::vector<std::string> args{std::string(ffmpeg), "-hide_banner", "-nostdin"};
    if (quiet) args.insert(args.end(), {"-loglevel", "error"});
    if (seek_s) {
        args.emplace_back("-ss");
        args.push_back(seconds_arg(*seek_s));
    }
    if (length_s) {
        args.emplace_back("-t");
        args.push_back(seconds_arg(*length_s));
    }
    args.insert(args.end(), {"-protocol_whitelist", "file", "-i", input_arg(file)});
    return args;
}

// Целое с начала text; сдвигает text за него.
std::optional<int> take_int(std::string_view& text) {
    int value = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (ec != std::errc{} || end == text.data()) return std::nullopt;
    text.remove_prefix(static_cast<std::size_t>(end - text.data()));
    return value;
}

bool take_char(std::string_view& text, char c) {
    if (!text.starts_with(c)) return false;
    text.remove_prefix(1);
    return true;
}

}  // namespace

Clip clamp_clip(Clip clip, double duration_s) {
    if (!std::isfinite(clip.length_s)) clip.length_s = kMinClipS;
    if (!std::isfinite(clip.start_s)) clip.start_s = 0.0;
    clip.length_s = std::clamp(clip.length_s, kMinClipS, kMaxClipS);
    if (std::isfinite(duration_s) && duration_s > 0.0) {
        clip.length_s = std::min(clip.length_s, duration_s);
        clip.start_s = std::min(clip.start_s, duration_s - clip.length_s);
    }
    clip.start_s = std::max(clip.start_s, 0.0);
    return clip;
}

int clip_frames(const Clip& clip) {
    const double frames = std::isfinite(clip.length_s) ? std::round(clip.length_s * 2.0) : 2.0;
    return static_cast<int>(std::clamp(frames, 2.0, static_cast<double>(kMaxVideoFrames)));
}

std::string format_clip_time(double s) {
    const long long tenths = std::isfinite(s) ? std::llround(std::max(s, 0.0) * 10.0) : 0;
    const long long whole = tenths / 10;
    const long long hours = whole / 3600;
    const long long minutes = whole / 60 % 60;
    const long long seconds = whole % 60;
    if (hours > 0) return std::format("{}:{:02}:{:02}.{}", hours, minutes, seconds, tenths % 10);
    return std::format("{}:{:02}.{}", minutes, seconds, tenths % 10);
}

std::string file_name(std::string_view path) {
    const std::size_t slash = path.find_last_of("/\\");
    return std::string(slash == std::string_view::npos ? path : path.substr(slash + 1));
}

std::vector<std::string> probe_args(std::string_view ffmpeg, std::string_view file) {
    return head(ffmpeg, file, false, std::nullopt, std::nullopt);
}

std::optional<double> parse_duration(std::string_view output) {
    constexpr std::string_view kKey = "Duration: ";
    const std::size_t at = output.find(kKey);
    if (at == std::string_view::npos) return std::nullopt;
    std::string_view text = output.substr(at + kKey.size());
    const std::optional<int> hours = take_int(text);
    if (!hours || !take_char(text, ':')) return std::nullopt;
    const std::optional<int> minutes = take_int(text);
    if (!minutes || !take_char(text, ':')) return std::nullopt;
    double seconds = 0.0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), seconds);
    if (ec != std::errc{} || end == text.data()) return std::nullopt;
    if (*hours < 0 || *minutes < 0 || *minutes > 59 || seconds < 0.0 || seconds >= 60.0)
        return std::nullopt;
    return *hours * 3600.0 + *minutes * 60.0 + seconds;
}

std::vector<std::string> thumb_args(std::string_view ffmpeg, std::string_view file, double at_s,
                                    std::string_view out_path) {
    std::vector<std::string> args = head(ffmpeg, file, true, std::max(at_s, 0.0), std::nullopt);
    args.insert(args.end(),
                {"-an", "-frames:v", "1", "-vf", std::format("scale={}:-2", kThumbWidth), "-update",
                 "1", "-y", std::string(out_path)});
    return args;
}

std::vector<std::string> frames_args(std::string_view ffmpeg, std::string_view file,
                                     const Clip& clip, std::string_view out_pattern) {
    const int frames = clip_frames(clip);
    std::vector<std::string> args = head(ffmpeg, file, true, clip.start_s, clip.length_s);
    // Кадры поровну по отрезку; длинная сторона — не больше kMaxFrameSide,
    // меньшие кадры не растягиваются.
    const std::string filter = std::format(
        "fps={}/{},scale='min({},iw)':'min({},ih)':force_original_aspect_ratio=decrease", frames,
        seconds_arg(clip.length_s), kMaxFrameSide, kMaxFrameSide);
    args.insert(args.end(), {"-an", "-vf", filter, "-frames:v", std::to_string(frames), "-q:v", "5",
                             "-y", std::string(out_pattern)});
    return args;
}

bool is_ffmpeg_version(std::string_view output) {
    return output.starts_with("ffmpeg version ");
}

std::string ffmpeg_version(std::string_view output) {
    constexpr std::string_view kHead = "ffmpeg version ";
    if (!output.starts_with(kHead)) return {};
    const std::string_view rest = output.substr(kHead.size());
    return std::string(rest.substr(0, rest.find_first_of(" \r\n")));
}

}  // namespace aim::core
