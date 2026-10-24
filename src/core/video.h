#pragma once

// Сценарий по видео (D-99): отрезок записи игры и команды ffmpeg игрока —
// без процессов и файлов. Длительность записи — из того, что ffmpeg пишет
// о файле; кадр для шкалы — BMP (его читает SDL), кадры отрезка — JPEG
// поровну по отрезку, до kMaxFrameSide точек по длинной стороне. Вход —
// только локальный файл: протоколы сети ffmpeg запрещены, путь — как
// «file:», и имя, похожее на ключ, ключом не станет.

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aim::core {

/// Отрезок — не длиннее и не короче, с; кадров из него — не больше;
/// длинная сторона кадра — не больше, точек; шкала — кадр такой ширины.
inline constexpr double kMaxClipS = 10.0;
inline constexpr double kMinClipS = 1.0;
inline constexpr int kMaxVideoFrames = 20;
inline constexpr int kMaxFrameSide = 1280;
inline constexpr int kThumbWidth = 320;

/// Отрезок записи: начало и длина, с.
struct Clip {
    double start_s = 0.0;
    double length_s = 5.0;

    friend bool operator==(const Clip&, const Clip&) = default;
};
/// Отрезок в границах записи длиной duration_s: длина kMinClipS…kMaxClipS
/// (короче записи — вся запись), начало — так, чтобы отрезок не выходил за
/// её конец.
Clip clamp_clip(Clip clip, double duration_s);
/// Кадров из отрезка: по два в секунду, не больше kMaxVideoFrames, не меньше
/// двух.
int clip_frames(const Clip& clip);

/// Время записи для игрока: «1:23.4».
std::string format_clip_time(double s);
/// Имя файла записи для игрока: после последнего «/» или «\\».
std::string file_name(std::string_view path);

/// ffmpeg о файле: «ffmpeg -hide_banner -i файл» — длительность в его
/// выводе (ошибка «нет выходного файла» — так и должно быть).
std::vector<std::string> probe_args(std::string_view ffmpeg, std::string_view file);
/// Длительность записи из вывода ffmpeg: «Duration: ЧЧ:ММ:СС.сс»; нет или
/// «N/A» — пусто.
std::optional<double> parse_duration(std::string_view output);
/// Кадр в момент at_s шириной kThumbWidth — BMP в out_path.
std::vector<std::string> thumb_args(std::string_view ffmpeg, std::string_view file, double at_s,
                                    std::string_view out_path);
/// Кадры отрезка: clip_frames(clip) поровну по нему, JPEG, длинная
/// сторона — не больше kMaxFrameSide; out_pattern — путь с «%02d».
std::vector<std::string> frames_args(std::string_view ffmpeg, std::string_view file,
                                     const Clip& clip, std::string_view out_pattern);
/// Вывод ffmpeg — его версия: «ffmpeg version …».
bool is_ffmpeg_version(std::string_view output);
/// Версия из такого вывода — слово после «ffmpeg version»; нет — пусто.
std::string ffmpeg_version(std::string_view output);

}  // namespace aim::core
