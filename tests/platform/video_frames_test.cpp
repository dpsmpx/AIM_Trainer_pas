// Кадры записи игры (D-99): настоящий ffmpeg на записи testsrc, которую он
// сам и делает. Нет ffmpeg в системе (сборка для Windows под Wine) —
// проверки с ним пропускаются; без него — подсказка игроку.

#include "platform/video_frames.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace aim::platform {
namespace {

// Ждать задачу — пока не кончится: зависший ffmpeg убьёт её предел.
VideoResult finish(VideoTask& task) {
    while (!task.done())
        SDL_Delay(5);
    return task.result();
}

// Размер JPEG из его заголовка кадра (SOF0 или SOF2): ширина и высота.
std::pair<int, int> jpeg_size(const std::string& jpeg) {
    for (std::size_t i = 2; i + 9 < jpeg.size(); ++i) {
        const auto byte = [&](std::size_t at) { return static_cast<std::uint8_t>(jpeg[at]); };
        if (byte(i) == 0xFF && (byte(i + 1) == 0xC0 || byte(i + 1) == 0xC2))
            return {(byte(i + 7) << 8) | byte(i + 8), (byte(i + 5) << 8) | byte(i + 6)};
    }
    return {0, 0};
}

class VideoFramesTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::filesystem::remove_all(parent_);
        ASSERT_TRUE(SDL_CreateDirectory(parent_.c_str()));
        std::string problem;
        std::optional<TempFolder> folder = TempFolder::create(parent_, "frames", problem);
        if (folder) folder_ = std::make_unique<TempFolder>(std::move(*folder));
        ASSERT_TRUE(folder_) << problem;
    }
    void TearDown() override {
        folder_.reset();
        std::filesystem::remove_all(parent_);
    }

    [[nodiscard]] const TempFolder& folder() const { return *folder_; }

    // ffmpeg в системе есть.
    bool have_ffmpeg() {
        VideoTask task = VideoTask::check("ffmpeg", folder());
        return finish(task).ok;
    }

    // Запись testsrc 1920×1080, 12 с, по 10 кадров в секунду; пробел в
    // имени — как у записей игрока.
    std::string make_recording() {
        const std::string file = parent_ + "/my clip.mkv";
        FfmpegRun run(
            {"ffmpeg", "-hide_banner", "-nostdin", "-loglevel", "error", "-f", "lavfi", "-i",
             "testsrc=duration=12:size=1920x1080:rate=10", "-c:v", "mpeg4", "-y", file},
            parent_ + "/make.log");
        while (!run.done())
            SDL_Delay(5);
        return file;
    }

    // Каталог у каждого теста свой: CTest запускает их параллельно.
    std::string parent_ =
        std::filesystem::absolute(std::string("video_test_") +
                                  ::testing::UnitTest::GetInstance()->current_test_info()->name())
            .string();
    std::unique_ptr<TempFolder> folder_;
};

TEST_F(VideoFramesTest, MissingFfmpegGivesHint) {
    VideoTask task = VideoTask::check(parent_ + "/no-ffmpeg-here", folder());
    // Не запустился — готово сразу.
    ASSERT_TRUE(task.done());
    const VideoResult r = task.result();
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("ffmpeg.org"), std::string::npos) << r.error;
    EXPECT_NE(r.error.find("настройках нейросети"), std::string::npos) << r.error;
}

#ifndef _WIN32
TEST_F(VideoFramesTest, OtherProgramIsNotFfmpeg) {
    VideoTask task = VideoTask::check("/bin/echo", folder());
    const VideoResult r = finish(task);
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.error, "Это не ffmpeg: /bin/echo");
}
#endif

TEST_F(VideoFramesTest, DurationThumbAndFramesOfRecording) {
    if (!have_ffmpeg()) GTEST_SKIP() << "ffmpeg нет в системе";
    const std::string file = make_recording();
    VideoTask check = VideoTask::check("ffmpeg", folder());
    EXPECT_FALSE(finish(check).version.empty());

    VideoTask probe = VideoTask::probe("ffmpeg", file, folder());
    const VideoResult length = finish(probe);
    ASSERT_TRUE(length.ok) << length.error;
    EXPECT_NEAR(length.duration_s, 12.0, 0.2);

    VideoTask thumb = VideoTask::thumb("ffmpeg", file, 3.0, folder());
    const VideoResult shot = finish(thumb);
    ASSERT_TRUE(shot.ok) << shot.error;
    // Кадр шкалы читает сам SDL.
    SDL_Surface* s =
        SDL_LoadBMP_IO(SDL_IOFromConstMem(shot.thumb_bmp.data(), shot.thumb_bmp.size()), true);
    ASSERT_NE(s, nullptr) << SDL_GetError();
    EXPECT_EQ(s->w, core::kThumbWidth);
    EXPECT_EQ(s->h, 180);
    SDL_DestroySurface(s);
    EXPECT_FALSE(folder().files().exists("thumb.bmp"));

    const core::Clip clip{.start_s = 2.0, .length_s = 9.5};
    VideoTask frames = VideoTask::frames("ffmpeg", file, clip, folder());
    const VideoResult got = finish(frames);
    ASSERT_TRUE(got.ok) << got.error;
    // Кадров — сколько велено (без последнего, если отрезок кончился чуть
    // раньше), длинная сторона — до 1280.
    const auto wanted = static_cast<std::size_t>(core::clip_frames(clip));
    EXPECT_GE(got.frames.size(), wanted - 1);
    EXPECT_LE(got.frames.size(), wanted);
    for (const std::string& jpeg : got.frames) {
        ASSERT_GE(jpeg.size(), 2U);
        EXPECT_EQ(static_cast<std::uint8_t>(jpeg[0]), 0xFF);
        EXPECT_EQ(static_cast<std::uint8_t>(jpeg[1]), 0xD8);
        EXPECT_EQ(jpeg_size(jpeg), (std::pair{1280, 720}));
    }
    // Кадры забраны — во временной папке их нет.
    EXPECT_FALSE(folder().files().exists("frame_01.jpg"));
}

TEST_F(VideoFramesTest, BrokenRecordingGivesReason) {
    if (!have_ffmpeg()) GTEST_SKIP() << "ffmpeg нет в системе";
    std::string error;
    const Storage dir(parent_ + "/");
    ASSERT_TRUE(dir.write("notes.mp4", "не видео", error)) << error;
    VideoTask probe = VideoTask::probe("ffmpeg", parent_ + "/notes.mp4", folder());
    const VideoResult r = finish(probe);
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(r.error.starts_with("ffmpeg не прочёл запись: ")) << r.error;
    // Строка «нет выходного файла» — не причина.
    EXPECT_EQ(r.error.find("At least one output"), std::string::npos) << r.error;

    VideoTask frames =
        VideoTask::frames("ffmpeg", parent_ + "/none.mp4", {.start_s = 0, .length_s = 5}, folder());
    const VideoResult none = finish(frames);
    EXPECT_FALSE(none.ok);
    EXPECT_TRUE(none.error.starts_with("Кадры не получены: ")) << none.error;
}

TEST_F(VideoFramesTest, HangingFfmpegIsStopped) {
    if (!have_ffmpeg()) GTEST_SKIP() << "ffmpeg нет в системе";
    // -re: десять минут записи — в реальном времени.
    const std::vector<std::string> args{
        "ffmpeg", "-hide_banner",         "-nostdin", "-re",  "-f", "lavfi",
        "-i",     "testsrc=duration=600", "-f",       "null", "-"};
    const std::uint64_t start = SDL_GetTicks();
    FfmpegRun slow(args, parent_ + "/slow.log", 0.3);
    while (!slow.done())
        SDL_Delay(5);
    EXPECT_EQ(slow.error(), "ffmpeg не ответил вовремя — остановлен");
    // Не кончился — деструктор убивает его, не дожидаясь.
    { const FfmpegRun dropped(args, parent_ + "/dropped.log"); }
    EXPECT_LT(SDL_GetTicks() - start, 10'000U);
}

TEST_F(VideoFramesTest, TempFolderStartsEmptyAndGoesAway) {
    std::string error;
    ASSERT_TRUE(folder().files().write("frame_01.jpg", "old", error)) << error;
    ASSERT_TRUE(folder().files().write("thumb.bmp", "old", error)) << error;
    folder().clear("frame_");
    EXPECT_FALSE(folder().files().exists("frame_01.jpg"));
    EXPECT_TRUE(folder().files().exists("thumb.bmp"));
    // Остатки прошлой программы — удаляются при создании.
    std::string problem;
    std::string dir;
    if (const std::optional<TempFolder> again = TempFolder::create(parent_, "frames", problem)) {
        EXPECT_FALSE(again->files().exists("thumb.bmp"));
        dir = again->files().dir();
    } else {
        FAIL() << problem;
    }
    // Объект ушёл — папки нет.
    EXPECT_FALSE(std::filesystem::exists(dir));
    EXPECT_FALSE(system_temp_dir().empty());
}

}  // namespace
}  // namespace aim::platform
