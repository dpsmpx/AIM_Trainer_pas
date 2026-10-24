#include "app/ai_session.h"

#include <algorithm>
#include <utility>

#include "app/player_files.h"
#include "core/lang.h"

namespace aim::app {

namespace {

// Проверка подключения: одно обращение, модель отвечает словом.
constexpr std::string_view kCheckRequest =
    "Connection check: reply with the single word OK and do not call any tools.";

}  // namespace

core::AiUsage AiSession::usage(const core::LocalTime& now) const {
    core::AiUsage u = files_.ai().usage;
    core::roll_day(u, now);
    return u;
}

void AiSession::save_usage(const core::AiUsage& usage, std::vector<std::string>& messages) {
    core::AiSettings s = files_.ai();
    s.usage = usage;
    std::string error;
    if (!files_.save_ai(s, error)) messages.push_back(core::trf("Расход не записан: {}", error));
}

void AiSession::start(core::Agent agent, bool check, std::string model) {
    cancel();
    run_.emplace(Run{.agent = std::move(agent),
                     .check = check,
                     .model = std::move(model),
                     .tokens_in = 0,
                     .tokens_out = 0});
}

void AiSession::send(const core::AiSend& s, const core::LocalTime& now) {
    if (s.video) {
        // Кадры — сперва: обращения к модели считаются, когда она спрошена.
        cancel();
        pending_ = s;
        video_.frames(*s.video);
        return;
    }
    const int left = core::requests_left(usage(now), s.requests_per_day);
    start(core::Agent(s.settings, s.draft, s.request, left), false, core::model_of(s.settings));
}

void AiSession::frames_ready(core::AiPanel& panel, const core::LocalTime& now) {
    std::optional<platform::VideoResult> frames = video_.take_frames();
    if (!frames) return;
    const core::AiSend s = std::exchange(pending_, std::nullopt).value_or(core::AiSend{});
    if (!s.video) return;
    if (!frames->ok) {
        panel.finished({.ok = false,
                        .reply = {},
                        .plan = {},
                        .notes = {},
                        .error = std::move(frames->error),
                        .result = s.draft,
                        .changed = false});
        return;
    }
    // Наружу — кадры, игра и длина отрезка: файла и его пути нет (D-99).
    const core::VideoBrief brief{.game = s.video->game,
                                 .length_s = s.video->clip.length_s,
                                 .frames = std::move(frames->frames)};
    const int left = core::requests_left(usage(now), s.requests_per_day);
    start(core::Agent(s.settings, s.draft, s.request, left, &brief), false,
          core::model_of(s.settings));
}

void AiSession::check(const core::AiCheck& c, const core::LocalTime& now) {
    const int left = std::min(1, core::requests_left(usage(now), c.requests_per_day));
    start(core::Agent(c.settings, c.draft, kCheckRequest, left), true, core::model_of(c.settings));
}

void AiSession::cancel() {
    // HttpCall прерывает запрос сам (platform/http.h), ffmpeg убивает
    // VideoTask.
    if (pending_) video_.cancel_frames();
    pending_.reset();
    call_.reset();
    run_.reset();
}

core::AiKeyState AiSession::key_state(core::Provider provider) {
    core::AiKeyState state;
    state.persistent = keys_.persistent(state.why);
    if (const std::optional<std::string> key = keys_.load(core::provider_word(provider))) {
        state.has_key = !key->empty();
        state.tail = key->size() > 4 ? key->substr(key->size() - 4) : std::string{};
    }
    return state;
}

void AiSession::take(Run& run, const platform::HttpResponse& r, core::AiPanel& panel,
                     const core::LocalTime& now, std::vector<std::string>& messages) {
    core::Agent& agent = run.agent;
    if (r.status == 0)
        agent.fail(r.error);
    else
        agent.answer(r.status, r.body);
    // Токены по ответу — в расход за день и всего.
    const long long tokens =
        agent.tokens_in() + agent.tokens_out() - run.tokens_in - run.tokens_out;
    run.tokens_in = agent.tokens_in();
    run.tokens_out = agent.tokens_out();
    if (tokens == 0) return;
    core::AiUsage u = usage(now);
    u.tokens_day += tokens;
    u.tokens_total += tokens;
    save_usage(u, messages);
    panel.set_usage(u);
}

void AiSession::update(core::AiPanel& panel, const core::LocalTime& now,
                       std::vector<std::string>& messages) {
    if (pending_) frames_ready(panel, now);
    if (!run_) return;
    Run& run = *run_;
    core::Agent& agent = run.agent;
    if (call_ && call_->done()) {
        const platform::HttpResponse r = call_->result();
        call_.reset();
        take(run, r, panel, now, messages);
    }
    // Подмена сети отвечает сразу: весь разговор — за кадр.
    while (agent.state() == core::Agent::State::Waiting && !call_) {
        // Обращение — в счёт «Запросов в день» до отправки.
        core::AiUsage u = usage(now);
        if (core::requests_left(u, files_.ai().requests_per_day) == 0) {
            agent.fail(std::string(core::tr("Запросы к нейросети на сегодня кончились")));
            break;
        }
        ++u.requests;
        save_usage(u, messages);
        panel.set_usage(u);
        panel.progress(agent.calls());
        if (fake_) {
            take(run, fake_(agent.request()), panel, now, messages);
            continue;
        }
        const core::ProviderSettings& p = agent.settings();
        const std::string key = keys_.load(core::provider_word(p.provider)).value_or("");
        call_ = std::make_unique<platform::HttpCall>(agent.request(), key);
    }
    if (agent.state() == core::Agent::State::Waiting) return;
    const bool ok = agent.state() == core::Agent::State::Done;
    if (run.check) {
        panel.checked(
            ok, ok ? core::trf("Подключение есть: модель {} ответила", run.model) : agent.error());
    } else {
        panel.finished({.ok = ok,
                        .reply = agent.reply(),
                        .plan = agent.edit().plan(),
                        .notes = agent.notes(),
                        .error = agent.error(),
                        .result = agent.edit().draft(),
                        .changed = agent.edit().changed()});
    }
    run_.reset();
}

}  // namespace aim::app
