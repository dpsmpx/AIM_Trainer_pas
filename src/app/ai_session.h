#pragma once

// Разговор с нейросетью в программе (D-98): агент core::Agent и запрос
// platform::HttpCall по кадрам — окно не ждёт сети. Ключ — из системного
// хранилища в момент запроса; обращения и токены — в расход
// aim_trainer.ini; итог — панели нейросети редактора. С записью игры
// (D-99) — сперва кадры отрезка (VideoSession), затем разговор.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "app/video_session.h"
#include "core/ai_agent.h"
#include "core/ai_panel.h"
#include "platform/http.h"
#include "platform/key_store.h"

namespace aim::app {

class PlayerFiles;

class AiSession {
public:
    AiSession(PlayerFiles& files, platform::KeyStore& keys, VideoSession& video)
        : files_(files), keys_(keys), video_(video) {}

    /// «Отправить» и «Проверить подключение» в панели.
    void send(const core::AiSend& s, const core::LocalTime& now);
    void check(const core::AiCheck& c, const core::LocalTime& now);
    /// «Прервать» или редактор закрыт: ответ, если придёт, не нужен.
    void cancel();
    /// Каждый кадр: ответ пришёл — агенту; агент ждёт — запрос в сеть; итог
    /// — панели. Сообщения игроку — в messages.
    void update(core::AiPanel& panel, const core::LocalTime& now,
                std::vector<std::string>& messages);
    [[nodiscard]] bool busy() const { return run_.has_value() || pending_.has_value(); }
    /// Подмена сети в проверках (обход экранов): ответ на запрос сразу.
    using Fetch = std::function<platform::HttpResponse(const core::HttpRequest&)>;
    void set_fake(Fetch fetch) { fake_ = std::move(fetch); }

    /// Ключ поставщика для панели: задан ли, последние знаки, хранилище.
    core::AiKeyState key_state(core::Provider provider);

private:
    struct Run {
        core::Agent agent;
        bool check = false;
        std::string model;
        long long tokens_in = 0;  ///< уже в расходе
        long long tokens_out = 0;
    };
    /// Расход за день — к сегодня; записать — в aim_trainer.ini.
    [[nodiscard]] core::AiUsage usage(const core::LocalTime& now) const;
    void save_usage(const core::AiUsage& usage, std::vector<std::string>& messages);
    void start(core::Agent agent, bool check, std::string model);
    /// Кадры отрезка готовы — разговор с ними; нет — итог панели с причиной.
    void frames_ready(core::AiPanel& panel, const core::LocalTime& now);
    /// Ответ поставщика — агенту, токены — в расход.
    void take(Run& run, const platform::HttpResponse& r, core::AiPanel& panel,
              const core::LocalTime& now, std::vector<std::string>& messages);

    PlayerFiles& files_;
    platform::KeyStore& keys_;
    VideoSession& video_;
    /// «Отправить» с записью: ждёт кадров отрезка.
    std::optional<core::AiSend> pending_;
    std::optional<Run> run_;
    std::unique_ptr<platform::HttpCall> call_;
    Fetch fake_;
};

}  // namespace aim::app
