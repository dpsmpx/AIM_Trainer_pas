#pragma once

// Запись игры для нейросети (D-99) в программе: задачи ffmpeg игрока
// (platform/video_frames.h) по кадрам окна — проверка ffmpeg, длительность
// записи, кадр шкалы, кадры отрезка. Итоги проверки, длительности и кадра
// шкалы — панели нейросети; кадры отрезка забирает разговор (AiSession).
// Папка кадров — временная: создаётся при первой задаче, удаляется вместе
// с программой.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "core/ai_panel.h"
#include "platform/video_frames.h"

namespace aim::app {

class VideoSession {
public:
    /// Папка кадров — в parent; пусто — $AIM_TRAINER_DATA_DIR, если задана
    /// (проверки), иначе системная папка временных файлов.
    explicit VideoSession(std::string parent = {}) : parent_(std::move(parent)) {}

    /// Запросы панели: проверить ffmpeg, прочитать запись, кадр шкалы.
    void check(const core::FfmpegCheck& c);
    void probe(const core::VideoProbe& p);
    /// Кадр шкалы: пока готовится прежний — новый ждёт, лишние — забываются.
    void thumb(const core::VideoThumb& t);
    /// Каждый кадр: готовое — панели.
    void update(core::AiPanel& panel);

    /// Кадры отрезка для разговора; прежние — прерваны.
    void frames(const core::AiVideoSend& v);
    /// Кадры готовы — итог, один раз; ещё нет или не просили — пусто.
    std::optional<platform::VideoResult> take_frames();
    void cancel_frames();

    /// Подмена ffmpeg в проверках (обход экранов): итог задачи — сразу.
    using Fake = std::function<platform::VideoResult(platform::VideoTask::Kind)>;
    void set_fake(Fake fake) { fake_ = std::move(fake); }

private:
    /// Задача одного вида: идёт или её итог ждёт выдачи.
    struct Slot {
        std::optional<platform::VideoTask> task;
        std::optional<platform::VideoResult> ready;
        std::string path;  ///< запись задачи: итог по прежней — не панели
    };
    /// Задача kind в слоте: прежняя прерывается; с подменой — итог сразу.
    template <class Make>
    void start(Slot& slot, platform::VideoTask::Kind kind, std::string path, Make make);
    /// Задача кончилась — её итог в ready.
    static void poll(Slot& slot);

    std::string parent_;
    std::optional<platform::TempFolder> folder_;
    std::string folder_problem_;
    Slot check_;
    Slot probe_;
    Slot thumb_;
    Slot frames_;
    std::optional<core::VideoThumb> next_thumb_;
    Fake fake_;
};

}  // namespace aim::app
