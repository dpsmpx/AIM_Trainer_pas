#include "core/ai_provider.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>

#include "core/lang.h"

namespace aim::core {

namespace {

// Версия API Anthropic и бета резервной модели на отказ (D-98, сверено
// 24.10.2026): при отказе по правилам безопасности запрос повторяет
// рекомендованная поставщиком модель — только у моделей из списка.
constexpr std::string_view kAnthropicVersion = "2026-10-21";
constexpr std::string_view kAnthropicFallbackBeta = "server-side-fallback-2026-07-01";
constexpr std::array<std::string_view, 4> kAnthropicFallbackModels{
    "claude-fable-5-1", "claude-opus-5-5", "claude-opus-5", "claude-sonnet-5-5"};
// Место на ответ модели Anthropic: без потока — не больше, чем успевает
// HTTP-запрос.
constexpr int kAnthropicMaxTokens = 16000;

Json str(std::string_view s) {
    return Json::string(std::string(s));
}

std::string lower(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(), [](char c) {
        return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    });
    return out;
}

// Текст ошибки из тела ответа: error.message, error строкой или message.
std::string provider_message(const Json* body) {
    if (body == nullptr) return {};
    if (const Json* e = body->find("error")) {
        if (const std::string* s = e->as_string()) return *s;
        if (std::optional<std::string> m = e->string_at("message")) return *m;
    }
    return body->string_at("message").value_or("");
}

ProviderReply failure(std::string error) {
    ProviderReply r;
    r.error = std::move(error);
    return r;
}

ProviderReply http_failure(int status, const Json* body) {
    std::string message = provider_message(body);
    if (message.empty()) message = tr("без пояснения");
    return failure(trf("Ошибка поставщика (HTTP {}): {}", status, message));
}

// Токенов в одном ответе — не больше: число из недоверенного ответа не
// переполнит счётчик.
constexpr double kMaxReplyTokens = 1e12;

long long count(const Json& usage, std::string_view key) {
    const Json* v = usage.find(key);
    const std::optional<double> n = v != nullptr ? v->as_number() : std::nullopt;
    return n && *n > 0 ? static_cast<long long>(std::min(*n, kMaxReplyTokens)) : 0;
}

// Параметры вызова строкой JSON (OpenAI): объект — в args, иначе — bad_args.
void parse_args(ToolCall& call, const std::string* arguments) {
    std::string error;
    std::optional<Json> args =
        arguments != nullptr ? parse_json(*arguments, &error) : std::optional<Json>{};
    if (args && (args->kind() == Json::Kind::Object || args->is_null())) {
        call.args = std::move(*args);
        return;
    }
    call.bad_args = error.empty() ? "arguments must be a JSON object"
                                  : "arguments are not valid JSON: " + error;
}

// ---- Anthropic Messages API ----

bool anthropic_fallback(std::string_view model) {
    return std::ranges::find(kAnthropicFallbackModels, model) != kAnthropicFallbackModels.end();
}

HttpRequest anthropic_request(const std::string& model, std::string_view instructions,
                              const std::vector<OperationSpec>& operations,
                              const std::vector<Json>& history) {
    HttpRequest r;
    r.url = "https://api.anthropic.com/v1/messages";
    r.headers = {{"content-type", "application/json"},
                 {"anthropic-version", std::string(kAnthropicVersion)}};
    r.key_header = "x-api-key";
    Json body = Json::object();
    body.set("model", str(model));
    body.set("max_tokens", Json::number(kAnthropicMaxTokens));
    body.set("system", str(instructions));
    Json& tools = body.set("tools", Json::array());
    for (const OperationSpec& op : operations) {
        Json& t = tools.push(Json::object());
        t.set("name", str(op.name));
        t.set("description", str(op.description));
        t.set("input_schema", op.parameters.clone());
    }
    Json& messages = body.set("messages", Json::array());
    for (const Json& item : history)
        messages.push(item.clone());
    if (anthropic_fallback(model)) {
        r.headers.emplace_back("anthropic-beta", std::string(kAnthropicFallbackBeta));
        body.set("fallbacks", str("default"));
    }
    // Кэш запроса: метка ставится на последний блок, следующее обращение
    // круга читает правила, операции, кадры и разговор до неё из кэша — по
    // цене в десятки раз ниже.
    body.set("cache_control", Json::object()).set("type", str("ephemeral"));
    r.body = write_json(body);
    return r;
}

ProviderReply anthropic_reply(const Json& body) {
    ProviderReply r;
    const std::optional<std::string> stop = body.string_at("stop_reason");
    if (stop == "refusal") return failure(std::string(tr("Модель отказалась выполнить запрос")));
    const Json* content = body.find("content");
    if (content == nullptr || content->kind() != Json::Kind::Array)
        return failure(std::string(tr("Ответ поставщика не разобран")));
    for (const Json& block : content->items()) {
        const std::optional<std::string> type = block.string_at("type");
        if (type == "text") {
            if (!r.text.empty()) r.text += "\n";
            r.text += block.string_at("text").value_or("");
        } else if (type == "tool_use") {
            ToolCall call;
            call.id = block.string_at("id").value_or("");
            call.name = block.string_at("name").value_or("");
            const Json* input = block.find("input");
            if (input != nullptr && input->kind() == Json::Kind::Object)
                call.args = input->clone();
            else
                call.bad_args = "input must be a JSON object";
            r.calls.push_back(std::move(call));
        }
    }
    // Ответ — как пришёл, с блоками размышлений: их возвращают без правки.
    Json message = Json::object();
    message.set("role", str("assistant"));
    message.set("content", content->clone());
    r.history.push_back(std::move(message));
    r.truncated = stop == "max_tokens";
    if (const Json* usage = body.find("usage")) {
        r.tokens_in = count(*usage, "input_tokens") + count(*usage, "cache_creation_input_tokens") +
                      count(*usage, "cache_read_input_tokens");
        r.tokens_out = count(*usage, "output_tokens");
    }
    r.ok = true;
    return r;
}

// ---- OpenAI Responses API ----

Json function_tool(const OperationSpec& op) {
    Json t = Json::object();
    t.set("type", str("function"));
    t.set("name", str(op.name));
    t.set("description", str(op.description));
    t.set("parameters", op.parameters.clone());
    return t;
}

HttpRequest openai_request(const std::string& model, std::string_view instructions,
                           const std::vector<OperationSpec>& operations,
                           const std::vector<Json>& history) {
    HttpRequest r;
    r.url = "https://api.openai.com/v1/responses";
    r.headers = {{"content-type", "application/json"}};
    r.key_header = "Authorization";
    r.key_prefix = "Bearer ";
    Json body = Json::object();
    body.set("model", str(model));
    body.set("instructions", str(instructions));
    Json& tools = body.set("tools", Json::array());
    for (const OperationSpec& op : operations) {
        // Необязательные параметры строгому режиму не годятся.
        tools.push(function_tool(op)).set("strict", Json::boolean(false));
    }
    Json& input = body.set("input", Json::array());
    for (const Json& item : history)
        input.push(item.clone());
    // Разговор не хранится у поставщика: история — в каждом запросе, а
    // размышления модели — зашифрованными в её ответе.
    body.set("store", Json::boolean(false));
    body.set("include", Json::array()).push(str("reasoning.encrypted_content"));
    r.body = write_json(body);
    return r;
}

ProviderReply openai_reply(const Json& body) {
    ProviderReply r;
    const std::optional<std::string> status = body.string_at("status");
    if (status == "failed" || status == "cancelled") {
        std::string message = provider_message(&body);
        if (message.empty()) message = *status;
        return failure(trf("Поставщик не выполнил запрос: {}", message));
    }
    const Json* output = body.find("output");
    if (output == nullptr || output->kind() != Json::Kind::Array)
        return failure(std::string(tr("Ответ поставщика не разобран")));
    bool refused = false;
    for (const Json& item : output->items()) {
        const std::optional<std::string> type = item.string_at("type");
        if (type == "message") {
            const Json* content = item.find("content");
            if (content == nullptr) continue;
            for (const Json& part : content->items()) {
                const std::optional<std::string> kind = part.string_at("type");
                if (kind == "output_text") {
                    if (!r.text.empty()) r.text += "\n";
                    r.text += part.string_at("text").value_or("");
                } else if (kind == "refusal") {
                    refused = true;
                }
            }
        } else if (type == "function_call") {
            ToolCall call;
            call.id = item.string_at("call_id").value_or("");
            call.name = item.string_at("name").value_or("");
            const Json* arguments = item.find("arguments");
            parse_args(call, arguments != nullptr ? arguments->as_string() : nullptr);
            r.calls.push_back(std::move(call));
        }
        r.history.push_back(item.clone());
    }
    if (refused && r.calls.empty() && r.text.empty())
        return failure(std::string(tr("Модель отказалась выполнить запрос")));
    if (const Json* details = body.find("incomplete_details"))
        r.truncated = details->string_at("reason") == "max_output_tokens";
    if (const Json* usage = body.find("usage")) {
        r.tokens_in = count(*usage, "input_tokens");
        r.tokens_out = count(*usage, "output_tokens");
    }
    r.ok = true;
    return r;
}

// ---- Gemini Interactions API ----

HttpRequest gemini_request(const std::string& model, std::string_view instructions,
                           const std::vector<OperationSpec>& operations,
                           const std::vector<Json>& history) {
    HttpRequest r;
    r.url = "https://generativelanguage.googleapis.com/v1beta/interactions";
    r.headers = {{"content-type", "application/json"}};
    r.key_header = "x-goog-api-key";
    Json body = Json::object();
    body.set("model", str(model));
    body.set("system_instruction", str(instructions));
    Json& tools = body.set("tools", Json::array());
    for (const OperationSpec& op : operations)
        tools.push(function_tool(op));
    Json& input = body.set("input", Json::array());
    for (const Json& item : history)
        input.push(item.clone());
    body.set("store", Json::boolean(false));
    r.body = write_json(body);
    return r;
}

ProviderReply gemini_reply(const Json& body) {
    ProviderReply r;
    const std::optional<std::string> status = body.string_at("status");
    if (status == "failed" || status == "cancelled") {
        std::string message = provider_message(&body);
        if (message.empty()) message = *status;
        return failure(trf("Поставщик не выполнил запрос: {}", message));
    }
    const Json* steps = body.find("steps");
    if (steps == nullptr || steps->kind() != Json::Kind::Array)
        return failure(std::string(tr("Ответ поставщика не разобран")));
    for (const Json& step : steps->items()) {
        const std::optional<std::string> type = step.string_at("type");
        if (type == "model_output") {
            if (const Json* content = step.find("content")) {
                for (const Json& part : content->items()) {
                    if (part.string_at("type") != "text") continue;
                    if (!r.text.empty()) r.text += "\n";
                    r.text += part.string_at("text").value_or("");
                }
            }
        } else if (type == "function_call") {
            ToolCall call;
            call.id = step.string_at("id").value_or("");
            call.name = step.string_at("name").value_or("");
            const Json* arguments = step.find("arguments");
            if (arguments == nullptr || arguments->is_null())
                call.args = Json::object();
            else if (arguments->kind() == Json::Kind::Object)
                call.args = arguments->clone();
            else
                call.bad_args = "arguments must be a JSON object";
            r.calls.push_back(std::move(call));
        }
        // Шаги модели — как пришли, с размышлениями и их подписями.
        r.history.push_back(step.clone());
    }
    r.truncated = status == "incomplete";
    if (const Json* usage = body.find("usage")) {
        r.tokens_in = count(*usage, "total_input_tokens");
        r.tokens_out = count(*usage, "total_output_tokens") + count(*usage, "total_thought_tokens");
    }
    r.ok = true;
    return r;
}

// ---- Свой адрес: Chat Completions, как у OpenAI ----

std::string chat_url(std::string_view base) {
    std::string url(base);
    while (!url.empty() && url.back() == '/')
        url.pop_back();
    if (!url.ends_with("/chat/completions")) url += "/chat/completions";
    return url;
}

HttpRequest custom_request(const ProviderSettings& s, const std::string& model,
                           std::string_view instructions,
                           const std::vector<OperationSpec>& operations,
                           const std::vector<Json>& history) {
    HttpRequest r;
    r.url = chat_url(s.url);
    r.headers = {{"content-type", "application/json"}};
    r.key_header = "Authorization";
    r.key_prefix = "Bearer ";
    Json body = Json::object();
    body.set("model", str(model));
    Json& messages = body.set("messages", Json::array());
    Json& system = messages.push(Json::object());
    system.set("role", str("system"));
    system.set("content", str(instructions));
    for (const Json& item : history)
        messages.push(item.clone());
    Json& tools = body.set("tools", Json::array());
    for (const OperationSpec& op : operations) {
        Json& t = tools.push(Json::object());
        t.set("type", str("function"));
        Json& f = t.set("function", Json::object());
        f.set("name", str(op.name));
        f.set("description", str(op.description));
        f.set("parameters", op.parameters.clone());
    }
    r.body = write_json(body);
    return r;
}

ProviderReply custom_reply(const Json& body) {
    ProviderReply r;
    const Json* choices = body.find("choices");
    const Json* message = choices != nullptr && !choices->items().empty()
                              ? choices->items().front().find("message")
                              : nullptr;
    if (message == nullptr || message->kind() != Json::Kind::Object)
        return failure(std::string(tr("Ответ поставщика не разобран")));
    r.text = message->string_at("content").value_or("");
    if (const Json* calls = message->find("tool_calls")) {
        for (const Json& c : calls->items()) {
            ToolCall call;
            call.id = c.string_at("id").value_or("");
            const Json* f = c.find("function");
            call.name = f != nullptr ? f->string_at("name").value_or("") : "";
            const Json* arguments = f != nullptr ? f->find("arguments") : nullptr;
            parse_args(call, arguments != nullptr ? arguments->as_string() : nullptr);
            r.calls.push_back(std::move(call));
        }
    }
    if (r.calls.empty() && r.text.empty() && !message->string_at("refusal").value_or("").empty())
        return failure(std::string(tr("Модель отказалась выполнить запрос")));
    r.history.push_back(message->clone());
    r.truncated = choices->items().front().string_at("finish_reason") == "length";
    if (const Json* usage = body.find("usage")) {
        r.tokens_in = count(*usage, "prompt_tokens");
        r.tokens_out = count(*usage, "completion_tokens");
    }
    r.ok = true;
    return r;
}

}  // namespace

std::string_view provider_word(Provider p) {
    switch (p) {
        case Provider::Anthropic: return "anthropic";
        case Provider::OpenAI: return "openai";
        case Provider::Gemini: return "gemini";
        case Provider::Custom: return "custom";
    }
    return "anthropic";
}

std::optional<Provider> parse_provider(std::string_view word) {
    for (int i = 0; i < kProviderCount; ++i) {
        const auto p = static_cast<Provider>(i);
        if (provider_word(p) == word) return p;
    }
    return std::nullopt;
}

std::string provider_title(Provider p) {
    switch (p) {
        case Provider::Anthropic: return "Anthropic (Claude)";
        case Provider::OpenAI: return "OpenAI";
        case Provider::Gemini: return "Google Gemini";
        case Provider::Custom: return std::string(tr("Свой адрес"));
    }
    return {};
}

std::string_view default_model(Provider p) {
    // Сверено 24.10.2026: у Anthropic — модель по умолчанию его справки, у
    // OpenAI — средняя по цене модель с вызовом функций, у Gemini — модель
    // примеров справки.
    switch (p) {
        case Provider::Anthropic: return "claude-opus-5-5";
        case Provider::OpenAI: return "gpt-6.1-sol";
        case Provider::Gemini: return "gemini-3.8-flash";
        case Provider::Custom: return {};
    }
    return {};
}

std::string model_of(const ProviderSettings& s) {
    return s.model.empty() ? std::string(default_model(s.provider)) : s.model;
}

bool url_allowed(std::string_view url) {
    if (std::ranges::any_of(
            url, [](char c) { return static_cast<unsigned char>(c) <= 0x20U || c == '\x7f'; }))
        return false;
    const std::string low = lower(url);
    if (low.starts_with("https://")) return low.size() > 8 && low[8] != '/';
    if (!low.starts_with("http://")) return false;
    const std::string_view rest = std::string_view(low).substr(7);
    const std::size_t end = rest.find('/');
    std::string_view host = rest.substr(0, end);
    if (host.starts_with("[::1]")) return host.size() == 5 || host[5] == ':';
    host = host.substr(0, host.find(':'));
    return host == "localhost" || host == "127.0.0.1";
}

bool api_key_valid(std::string_view key) {
    return !key.empty() && key.size() <= kMaxApiKeyBytes &&
           std::ranges::all_of(key, [](char c) { return c > ' ' && c < '\x7f'; });
}

HttpRequest build_request(const ProviderSettings& s, std::string_view instructions,
                          const std::vector<OperationSpec>& operations,
                          const std::vector<Json>& history) {
    const std::string model = model_of(s);
    switch (s.provider) {
        case Provider::Anthropic:
            return anthropic_request(model, instructions, operations, history);
        case Provider::OpenAI: return openai_request(model, instructions, operations, history);
        case Provider::Gemini: return gemini_request(model, instructions, operations, history);
        case Provider::Custom: return custom_request(s, model, instructions, operations, history);
    }
    return {};
}

ProviderReply parse_reply(Provider p, int status, std::string_view body) {
    const std::optional<Json> json = parse_json(body);
    if (status != 200) return http_failure(status, json ? &*json : nullptr);
    if (!json || json->kind() != Json::Kind::Object)
        return failure(std::string(tr("Ответ поставщика не разобран")));
    switch (p) {
        case Provider::Anthropic: return anthropic_reply(*json);
        case Provider::OpenAI: return openai_reply(*json);
        case Provider::Gemini: return gemini_reply(*json);
        case Provider::Custom: return custom_reply(*json);
    }
    return failure(std::string(tr("Ответ поставщика не разобран")));
}

std::string base64(std::string_view bytes) {
    constexpr std::string_view kAlphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    std::size_t i = 0;
    for (; i + 2 < bytes.size(); i += 3) {
        const std::uint32_t n =
            static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i])) << 16U |
            static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i + 1])) << 8U |
            static_cast<unsigned char>(bytes[i + 2]);
        out += kAlphabet[n >> 18U & 63U];
        out += kAlphabet[n >> 12U & 63U];
        out += kAlphabet[n >> 6U & 63U];
        out += kAlphabet[n & 63U];
    }
    if (const std::size_t rest = bytes.size() - i; rest > 0) {
        std::uint32_t n = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i])) << 16U;
        if (rest == 2)
            n |= static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[i + 1])) << 8U;
        out += kAlphabet[n >> 18U & 63U];
        out += kAlphabet[n >> 12U & 63U];
        out += rest == 2 ? kAlphabet[n >> 6U & 63U] : '=';
        out += '=';
    }
    return out;
}

namespace {

// Часть сообщения в формате поставщика: текст или изображение JPEG.
Json text_part(Provider p, std::string_view text) {
    Json part = Json::object();
    part.set("type", str(p == Provider::OpenAI ? "input_text" : "text"));
    part.set("text", str(text));
    return part;
}

Json image_part(Provider p, std::string_view jpeg) {
    Json part = Json::object();
    const std::string data = base64(jpeg);
    switch (p) {
        case Provider::Anthropic: {
            part.set("type", str("image"));
            Json& source = part.set("source", Json::object());
            source.set("type", str("base64"));
            source.set("media_type", str("image/jpeg"));
            source.set("data", str(data));
            break;
        }
        case Provider::OpenAI:
            part.set("type", str("input_image"));
            part.set("image_url", str("data:image/jpeg;base64," + data));
            break;
        case Provider::Gemini:
            part.set("type", str("image"));
            part.set("data", str(data));
            part.set("mime_type", str("image/jpeg"));
            break;
        case Provider::Custom:
            part.set("type", str("image_url"));
            part.set("image_url", Json::object()).set("url", str("data:image/jpeg;base64," + data));
            break;
    }
    return part;
}

}  // namespace

void push_user_text(Provider p, std::vector<Json>& history, std::string_view text,
                    const std::vector<ImagePart>& images) {
    Json item = Json::object();
    if (p == Provider::Gemini)
        item.set("type", str("user_input"));
    else
        item.set("role", str("user"));
    // У OpenAI и своего адреса слова без изображений — строкой.
    if (images.empty() && (p == Provider::OpenAI || p == Provider::Custom)) {
        item.set("content", str(text));
        history.push_back(std::move(item));
        return;
    }
    Json& content = item.set("content", Json::array());
    if (p == Provider::Custom) content.push(text_part(p, text));
    for (const ImagePart& image : images) {
        content.push(text_part(p, image.label));
        content.push(image_part(p, image.jpeg));
    }
    if (p != Provider::Custom) content.push(text_part(p, text));
    history.push_back(std::move(item));
}

void push_results(Provider p, std::vector<Json>& history, const std::vector<ToolResult>& results) {
    if (results.empty()) return;
    if (p == Provider::Anthropic) {
        // Все итоги — одним сообщением игрока: так модель и дальше
        // вызывает операции сразу по нескольку.
        Json message = Json::object();
        message.set("role", str("user"));
        Json& content = message.set("content", Json::array());
        for (const ToolResult& res : results) {
            Json& block = content.push(Json::object());
            block.set("type", str("tool_result"));
            block.set("tool_use_id", str(res.id));
            block.set("content", str(write_json(res.reply)));
            if (res.error) block.set("is_error", Json::boolean(true));
        }
        history.push_back(std::move(message));
        return;
    }
    for (const ToolResult& res : results) {
        Json item = Json::object();
        switch (p) {
            case Provider::OpenAI:
                item.set("type", str("function_call_output"));
                item.set("call_id", str(res.id));
                item.set("output", str(write_json(res.reply)));
                break;
            case Provider::Gemini: {
                item.set("type", str("function_result"));
                item.set("name", str(res.name));
                item.set("call_id", str(res.id));
                Json& part = item.set("result", Json::array()).push(Json::object());
                part.set("type", str("text"));
                part.set("text", str(write_json(res.reply)));
                if (res.error) item.set("is_error", Json::boolean(true));
                break;
            }
            case Provider::Custom:
                item.set("role", str("tool"));
                item.set("tool_call_id", str(res.id));
                item.set("content", str(write_json(res.reply)));
                break;
            case Provider::Anthropic: break;
        }
        history.push_back(std::move(item));
    }
}

}  // namespace aim::core
