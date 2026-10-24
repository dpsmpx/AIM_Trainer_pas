// Сценарий по видео (D-99): отрезок в границах записи, число кадров, время
// для игрока и команды ffmpeg — вход только из файла.

#include "core/video.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <string>
#include <vector>

namespace aim::core {
namespace {

bool has(const std::vector<std::string>& args, std::string_view a) {
    return std::ranges::find(args, a) != args.end();
}

// Значение ключа key: следующий за ним аргумент.
std::string value_of(const std::vector<std::string>& args, std::string_view key) {
    const auto it = std::ranges::find(args, key);
    if (it == args.end() || it + 1 == args.end()) return {};
    return *(it + 1);
}

TEST(Clip, LengthWithinLimitsAndStartWithinRecording) {
    EXPECT_EQ(clamp_clip({.start_s = 0.0, .length_s = 30.0}, 120.0),
              (Clip{.start_s = 0.0, .length_s = kMaxClipS}));
    EXPECT_EQ(clamp_clip({.start_s = 5.0, .length_s = 0.2}, 120.0),
              (Clip{.start_s = 5.0, .length_s = kMinClipS}));
    // Отрезок не выходит за конец записи.
    EXPECT_EQ(clamp_clip({.start_s = 118.0, .length_s = 5.0}, 120.0),
              (Clip{.start_s = 115.0, .length_s = 5.0}));
    EXPECT_EQ(clamp_clip({.start_s = -3.0, .length_s = 5.0}, 120.0),
              (Clip{.start_s = 0.0, .length_s = 5.0}));
    // Запись короче отрезка — вся запись.
    EXPECT_EQ(clamp_clip({.start_s = 2.0, .length_s = 5.0}, 3.5),
              (Clip{.start_s = 0.0, .length_s = 3.5}));
    // Длительность не известна — только сами пределы.
    EXPECT_EQ(clamp_clip({.start_s = 500.0, .length_s = 5.0}, 0.0),
              (Clip{.start_s = 500.0, .length_s = 5.0}));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    EXPECT_EQ(clamp_clip({.start_s = nan, .length_s = nan}, 60.0),
              (Clip{.start_s = 0.0, .length_s = kMinClipS}));
}

TEST(Clip, TwoFramesPerSecondUpToLimit) {
    EXPECT_EQ(clip_frames({.start_s = 0.0, .length_s = 5.0}), 10);
    EXPECT_EQ(clip_frames({.start_s = 0.0, .length_s = kMaxClipS}), kMaxVideoFrames);
    EXPECT_EQ(clip_frames({.start_s = 0.0, .length_s = 0.4}), 2);
    EXPECT_EQ(clip_frames({.start_s = 0.0, .length_s = 60.0}), kMaxVideoFrames);
}

TEST(Clip, TimeForPlayer) {
    EXPECT_EQ(format_clip_time(0.0), "0:00.0");
    EXPECT_EQ(format_clip_time(83.44), "1:23.4");
    EXPECT_EQ(format_clip_time(59.96), "1:00.0");
    EXPECT_EQ(format_clip_time(3723.5), "1:02:03.5");
    EXPECT_EQ(format_clip_time(-2.0), "0:00.0");
    EXPECT_EQ(file_name("C:\\Видео\\peek 1.mp4"), "peek 1.mp4");
    EXPECT_EQ(file_name("/home/p/a.mkv"), "a.mkv");
    EXPECT_EQ(file_name("a.mkv"), "a.mkv");
}

TEST(VideoCommands, InputIsOnlyLocalFile) {
    // Имя, похожее на ключ ffmpeg, и адрес сети — всё равно путь к файлу.
    for (const std::string_view file : {"-y", "https://example.com/a.mp4", "C:\\Видео\\a b.mp4"}) {
        for (const std::vector<std::string>& args :
             {probe_args("ffmpeg", file), thumb_args("ffmpeg", file, 1.0, "out.bmp"),
              frames_args("ffmpeg", file, {.start_s = 1.0, .length_s = 5.0}, "f_%02d.jpg")}) {
            EXPECT_EQ(args.front(), "ffmpeg");
            EXPECT_EQ(value_of(args, "-i"), "file:" + std::string(file));
            EXPECT_EQ(value_of(args, "-protocol_whitelist"), "file");
            EXPECT_TRUE(has(args, "-nostdin"));
            // Запрет протоколов — у входа: до «-i».
            EXPECT_LT(std::ranges::find(args, "-protocol_whitelist"),
                      std::ranges::find(args, "-i"));
        }
    }
}

TEST(VideoCommands, FramesSpreadOverClip) {
    const std::vector<std::string> args =
        frames_args("/opt/ffmpeg", "a.mp4", {.start_s = 12.5, .length_s = 9.5}, "dir/f_%02d.jpg");
    EXPECT_EQ(value_of(args, "-ss"), "12.500");
    EXPECT_EQ(value_of(args, "-t"), "9.500");
    EXPECT_EQ(value_of(args, "-frames:v"), "19");
    EXPECT_TRUE(value_of(args, "-vf").starts_with("fps=19/9.500,scale='min(1280,iw)'"));
    EXPECT_EQ(args.back(), "dir/f_%02d.jpg");
    // Отрезок — до файла: ffmpeg переходит к началу, не разбирая всё до него.
    EXPECT_LT(std::ranges::find(args, "-ss"), std::ranges::find(args, "-i"));
}

TEST(VideoCommands, ThumbIsOneSmallBmp) {
    const std::vector<std::string> args = thumb_args("ffmpeg", "a.mp4", 61.25, "t.bmp");
    EXPECT_EQ(value_of(args, "-ss"), "61.250");
    EXPECT_EQ(value_of(args, "-frames:v"), "1");
    EXPECT_EQ(value_of(args, "-vf"), "scale=320:-2");
    EXPECT_EQ(args.back(), "t.bmp");
}

TEST(VideoCommands, DurationFromFfmpegOutput) {
    EXPECT_NEAR(parse_duration("Input #0, mov\n  Duration: 00:01:23.45, start: 0.000000, bitrate")
                    .value_or(-1.0),
                83.45, 1e-9);
    EXPECT_NEAR(parse_duration("  Duration: 01:00:00.00, start").value_or(-1.0), 3600.0, 1e-9);
    EXPECT_EQ(parse_duration("  Duration: N/A, bitrate: N/A"), std::nullopt);
    EXPECT_EQ(parse_duration("  Duration: 00:61:00.00"), std::nullopt);
    EXPECT_EQ(parse_duration("  Duration: 00:00"), std::nullopt);
    EXPECT_EQ(parse_duration("no such file"), std::nullopt);
    EXPECT_EQ(parse_duration(""), std::nullopt);
}

TEST(VideoCommands, VersionLooksLikeFfmpeg) {
    EXPECT_TRUE(is_ffmpeg_version("ffmpeg version 6.1.1-3ubuntu5 Copyright (c) 2000-2023"));
    EXPECT_FALSE(is_ffmpeg_version("ffprobe version 6.1.1"));
    EXPECT_FALSE(is_ffmpeg_version(""));
    EXPECT_EQ(ffmpeg_version("ffmpeg version 6.1.1-3ubuntu5 Copyright (c) 2000-2023"),
              "6.1.1-3ubuntu5");
    EXPECT_EQ(ffmpeg_version("ffmpeg version n7.1\r\nbuilt with gcc"), "n7.1");
    EXPECT_EQ(ffmpeg_version("ffprobe version 6.1.1"), "");
}

}  // namespace
}  // namespace aim::core
