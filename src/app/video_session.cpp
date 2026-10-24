#include "app/video_session.h"

#include <SDL3/SDL.h>

#include <string_view>
#include <utility>

#include "core/lang.h"

namespace aim::app {

namespace {

// Папка кадров во временной: одна на программу — вторую копию не даёт
// запустить SingleInstance (D-49).
constexpr std::string_view kFolderName = "AimTrainer-video";

platform::VideoResult failed(std::string error) {
    platform::VideoResult r;
    r.error = std::move(error);
    return r;
}

// Итог из слота — один раз.
platform::VideoResult take(std::optional<platform::VideoResult>& ready) {
    platform::VideoResult r = std::move(*ready);
    ready.reset();
    return r;
}

}  // namespace

template <class Make>
void VideoSession::start(Slot& slot, platform::VideoTask::Kind kind, std::string path, Make make) {
    // Прежняя задача — убрать до новой: у задач вида — те же файлы.
    slot.task.reset();
    slot.ready.reset();
    slot.path = std::move(path);
    if (fake_) {
        slot.ready = fake_(kind);
        return;
    }
    if (!folder_) {
        std::string parent = parent_;
        if (parent.empty()) {
            const char* forced = SDL_getenv("AIM_TRAINER_DATA_DIR");
            parent = forced != nullptr && *forced != '\0' ? std::string(forced)
                                                          : platform::system_temp_dir();
        }
        folder_ = platform::TempFolder::create(parent, kFolderName, folder_problem_);
    }
    if (!folder_) {
        slot.ready = failed(core::trf("Нет папки для кадров: {}", folder_problem_));
        return;
    }
    slot.task.emplace(make(*folder_));
}

void VideoSession::poll(Slot& slot) {
    if (!slot.task || !slot.task->done()) return;
    slot.ready = slot.task->result();
    slot.task.reset();
}

void VideoSession::check(const core::FfmpegCheck& c) {
    start(check_, platform::VideoTask::Kind::Check, {},
          [&](const platform::TempFolder& f) { return platform::VideoTask::check(c.ffmpeg, f); });
}

void VideoSession::probe(const core::VideoProbe& p) {
    start(probe_, platform::VideoTask::Kind::Probe, p.path, [&](const platform::TempFolder& f) {
        return platform::VideoTask::probe(p.ffmpeg, p.path, f);
    });
}

void VideoSession::thumb(const core::VideoThumb& t) {
    if (thumb_.task) {
        next_thumb_ = t;
        return;
    }
    start(thumb_, platform::VideoTask::Kind::Thumb, t.path, [&](const platform::TempFolder& f) {
        return platform::VideoTask::thumb(t.ffmpeg, t.path, t.at_s, f);
    });
}

void VideoSession::frames(const core::AiVideoSend& v) {
    start(frames_, platform::VideoTask::Kind::Frames, v.path, [&](const platform::TempFolder& f) {
        return platform::VideoTask::frames(v.ffmpeg, v.path, v.clip, f);
    });
}

std::optional<platform::VideoResult> VideoSession::take_frames() {
    poll(frames_);
    if (!frames_.ready) return std::nullopt;
    return take(frames_.ready);
}

void VideoSession::cancel_frames() {
    frames_.task.reset();
    frames_.ready.reset();
}

void VideoSession::update(core::AiPanel& panel) {
    poll(check_);
    if (check_.ready) {
        const platform::VideoResult r = take(check_.ready);
        panel.ffmpeg_checked(r.ok, r.ok ? core::trf("ffmpeg {} — работает", r.version) : r.error);
    }
    // Итог по записи, которую игрок уже сменил, — не панели.
    poll(probe_);
    if (probe_.ready) {
        platform::VideoResult r = take(probe_.ready);
        if (probe_.path == panel.video().path)
            panel.video_read(r.ok ? r.duration_s : 0.0, std::move(r.error));
    }
    poll(thumb_);
    if (thumb_.ready) {
        platform::VideoResult r = take(thumb_.ready);
        if (thumb_.path == panel.video().path)
            panel.video_thumb(std::move(r.thumb_bmp), std::move(r.error));
        if (next_thumb_) {
            const core::VideoThumb next = std::move(*next_thumb_);
            next_thumb_.reset();
            thumb(next);
        }
    }
}

}  // namespace aim::app
