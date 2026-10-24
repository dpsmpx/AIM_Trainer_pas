#include "core/ai_agent.h"

#include <algorithm>
#include <format>
#include <utility>

#include "core/lang.h"
#include "core/scenarios.h"

namespace aim::core {

namespace {

// Шаг между кадрами отрезка, с.
double frame_step(const VideoBrief& video) {
    return video.frames.empty() ? 0.0 : video.length_s / static_cast<double>(video.frames.size());
}

}  // namespace

std::vector<ImagePart> video_images(const VideoBrief& video) {
    std::vector<ImagePart> out;
    out.reserve(video.frames.size());
    const double step = frame_step(video);
    for (std::size_t i = 0; i < video.frames.size(); ++i)
        out.push_back({.label = std::format("Frame {} of {}, t = {:.2f} s", i + 1,
                                            video.frames.size(), static_cast<double>(i) * step),
                       .jpeg = video.frames[i]});
    return out;
}

std::string first_message(std::string_view request, const ScenarioDraft& scenario,
                          const VideoBrief* video) {
    std::string out(request);
    // Абзацы через пустую строку; запроса нет — без пустых строк в начале.
    const auto paragraph = [&out](std::string_view text) {
        if (!out.empty()) out += "\n\n";
        out += text;
    };
    if (video != nullptr) {
        if (!video->game.empty()) paragraph("Game: " + video->game);
        paragraph(std::format("Clip: {:.1f} s, {} frames, one every {:.2f} s.", video->length_s,
                              video->frames.size(), frame_step(*video)));
    }
    paragraph("Current scenario (JSON):\n" + write_json(scenario_json(scenario)));
    return out;
}

Agent::Agent(ProviderSettings settings, ScenarioDraft scenario, std::string_view request,
             int calls_left, const VideoBrief* video)
    : settings_(std::move(settings)),
      edit_(std::move(scenario)),
      operations_(scenario_operations()),
      instructions_(scenario_instructions()),
      limit_(std::clamp(calls_left, 0, kMaxModelCalls)) {
    if (limit_ == 0) {
        state_ = State::Failed;
        error_ = tr("Запросы к нейросети на сегодня кончились");
        return;
    }
    if (video != nullptr) instructions_ += video_instructions();
    push_user_text(settings_.provider, history_, first_message(request, edit_.base(), video),
                   video != nullptr ? video_images(*video) : std::vector<ImagePart>{});
    ask();
}

void Agent::ask() {
    request_ = build_request(settings_, instructions_, operations_, history_);
    ++calls_;
    state_ = State::Waiting;
}

void Agent::answer(int status, std::string_view body) {
    if (state_ != State::Waiting) return;
    ProviderReply r = parse_reply(settings_.provider, status, body);
    tokens_in_ += r.tokens_in;
    tokens_out_ += r.tokens_out;
    if (!r.ok) {
        fail(std::move(r.error));
        return;
    }
    for (Json& item : r.history)
        history_.push_back(std::move(item));
    if (!r.text.empty()) {
        if (!reply_.empty()) reply_ += "\n";
        reply_ += r.text;
    }
    if (r.truncated) notes_.emplace_back(tr("Ответ модели обрезан: ей не хватило места"));
    if (r.calls.empty()) {
        state_ = State::Done;
        return;
    }
    std::vector<ToolResult> results;
    results.reserve(r.calls.size());
    for (ToolCall& call : r.calls) {
        ToolResult res{.id = std::move(call.id), .name = call.name, .reply = {}, .error = false};
        if (!call.bad_args.empty()) {
            res.reply = Json::object();
            res.reply.set("error", Json::string(call.bad_args));
            res.error = true;
        } else {
            OperationResult op = edit_.apply(call.name, call.args);
            res.reply = std::move(op.reply);
            res.error = !op.ok;
        }
        results.push_back(std::move(res));
    }
    push_results(settings_.provider, history_, results);
    if (calls_ >= limit_) {
        notes_.emplace_back(tr("Обращения к модели на этот запрос кончились — правка остановлена"));
        state_ = State::Done;
        return;
    }
    ask();
}

void Agent::fail(std::string what) {
    if (state_ != State::Waiting) return;
    error_ = std::move(what);
    state_ = State::Failed;
}

void roll_day(AiUsage& usage, const LocalTime& now) {
    const LocalTime day{.year = now.year, .month = now.month, .day = now.day};
    if (usage.day == day) return;
    usage.day = day;
    usage.requests = 0;
    usage.tokens_day = 0;
}

int requests_left(const AiUsage& usage, int limit) {
    return std::max(0, limit - usage.requests);
}

ProviderSettings provider_settings(const AiSettings& s) {
    return {.provider = s.provider,
            .model = s.models.at(static_cast<std::size_t>(s.provider)),
            .url = s.url};
}

void step_ai_limit(AiSettings& s, int delta) {
    s.requests_per_day = std::clamp(s.requests_per_day + delta * kAiRequestsStep,
                                    kMinAiRequestsPerDay, kMaxAiRequestsPerDay);
}

namespace {

bool visible_ascii(std::string_view text, int max) {
    return std::cmp_less_equal(text.size(), max) &&
           std::ranges::all_of(text, [](char c) { return c > ' ' && c < '\x7f'; });
}

}  // namespace

bool model_valid(std::string_view model) {
    return visible_ascii(model, kMaxModelChars);
}

bool url_text_valid(std::string_view url) {
    return visible_ascii(url, kMaxUrlChars);
}

std::string ffmpeg_command(const AiSettings& s) {
    return s.ffmpeg.empty() ? std::string("ffmpeg") : s.ffmpeg;
}

bool ffmpeg_path_valid(std::string_view path) {
    return !path.empty() && clean_text(path, kMaxFfmpegPathChars) == path;
}

}  // namespace aim::core
