// Адаптеры поставщиков (D-98) на ответах по образцам их справки — без
// сети и без ключа.

#include "core/ai_provider.h"

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/lang.h"

namespace aim::core {
namespace {

Json body_of(const HttpRequest& r) {
    std::optional<Json> j = parse_json(r.body);
    if (!j) {
        ADD_FAILURE() << r.body;
        return Json{};
    }
    return std::move(*j);
}

Json json(std::string_view text) {
    std::optional<Json> j = parse_json(text);
    if (!j) {
        ADD_FAILURE() << text;
        return Json{};
    }
    return std::move(*j);
}

std::optional<std::string> header(const HttpRequest& r, std::string_view name) {
    for (const auto& [key, value] : r.headers)
        if (key == name) return value;
    return std::nullopt;
}

// Итоги операций списком: Json только перемещается.
template <class... R>
std::vector<ToolResult> results(R... r) {
    std::vector<ToolResult> out;
    (out.push_back(std::move(r)), ...);
    return out;
}

std::vector<Json> user_history(Provider p) {
    std::vector<Json> history;
    push_user_text(p, history, "Сделай разминку");
    return history;
}

TEST(AiProvider, Words) {
    for (int i = 0; i < kProviderCount; ++i) {
        const auto p = static_cast<Provider>(i);
        EXPECT_EQ(parse_provider(provider_word(p)), p);
        EXPECT_FALSE(provider_title(p).empty());
        EXPECT_EQ(default_model(p).empty(), p == Provider::Custom);
    }
    EXPECT_FALSE(parse_provider("claude").has_value());
    EXPECT_EQ(model_of({.provider = Provider::Gemini, .model = {}, .url = {}}), "gemini-3.8-flash");
    EXPECT_EQ(model_of({.provider = Provider::OpenAI, .model = "gpt-6-luna", .url = {}}),
              "gpt-6-luna");
}

TEST(AiProvider, UrlAllowed) {
    for (const char* ok :
         {"https://openrouter.ai/api/v1", "HTTPS://example.com", "http://localhost:11434/v1",
          "http://127.0.0.1:1234/v1", "http://localhost", "http://[::1]:8080/v1"})
        EXPECT_TRUE(url_allowed(ok)) << ok;
    for (const char* bad :
         {"", "https://", "https:///x", "http://example.com/v1", "http://localhost.example.com/v1",
          "http://127.0.0.2/v1", "ftp://localhost", "localhost:11434", "https://exa mple.com",
          "http://[::2]:80"})
        EXPECT_FALSE(url_allowed(bad)) << bad;
}

TEST(AiProvider, ApiKeyValid) {
    EXPECT_TRUE(api_key_valid("sk-ant-api03-AbC_123"));
    EXPECT_TRUE(api_key_valid(std::string(kMaxApiKeyBytes, 'k')));
    EXPECT_FALSE(api_key_valid(std::string(kMaxApiKeyBytes + 1, 'k')));
    for (const char* bad : {"", "sk ant", "sk\r\nX-Evil: 1", "ключ", "sk\t1", "sk\x7f"})
        EXPECT_FALSE(api_key_valid(bad)) << bad;
}

TEST(AiProvider, Base64ByRfc4648) {
    EXPECT_EQ(base64(""), "");
    EXPECT_EQ(base64("f"), "Zg==");
    EXPECT_EQ(base64("fo"), "Zm8=");
    EXPECT_EQ(base64("foo"), "Zm9v");
    EXPECT_EQ(base64("foob"), "Zm9vYg==");
    EXPECT_EQ(base64("fooba"), "Zm9vYmE=");
    EXPECT_EQ(base64("foobar"), "Zm9vYmFy");
    // Начало JPEG и байты старше 127.
    EXPECT_EQ(base64("\xFF\xD8\xFF"), "/9j/");
    EXPECT_EQ(base64("\xFB\xEF\xBE"), "++++");
}

// Кадры записи (D-99): «JPG» и «PNG» вместо настоящих — в Base64 «SlBH» и
// «UE5H».
std::vector<ImagePart> two_frames() {
    return {{.label = "Frame 1 of 2, t = 0.00 s", .jpeg = "JPG"},
            {.label = "Frame 2 of 2, t = 2.50 s", .jpeg = "PNG"}};
}

std::string with_frames(Provider p) {
    std::vector<Json> history;
    push_user_text(p, history, "Сделай как в записи", two_frames());
    EXPECT_EQ(history.size(), 1U);
    return history.empty() ? std::string{} : write_json(history.front());
}

TEST(AiProvider, FramesBeforeWordsInFirstMessage) {
    EXPECT_EQ(
        with_frames(Provider::Anthropic),
        R"({"role":"user","content":[{"type":"text","text":"Frame 1 of 2, t = 0.00 s"},)"
        R"({"type":"image","source":{"type":"base64","media_type":"image/jpeg","data":"SlBH"}},)"
        R"({"type":"text","text":"Frame 2 of 2, t = 2.50 s"},)"
        R"({"type":"image","source":{"type":"base64","media_type":"image/jpeg","data":"UE5H"}},)"
        R"({"type":"text","text":"Сделай как в записи"}]})");
    EXPECT_EQ(
        with_frames(Provider::OpenAI),
        R"({"role":"user","content":[{"type":"input_text","text":"Frame 1 of 2, t = 0.00 s"},)"
        R"({"type":"input_image","image_url":"data:image/jpeg;base64,SlBH"},)"
        R"({"type":"input_text","text":"Frame 2 of 2, t = 2.50 s"},)"
        R"({"type":"input_image","image_url":"data:image/jpeg;base64,UE5H"},)"
        R"({"type":"input_text","text":"Сделай как в записи"}]})");
    EXPECT_EQ(
        with_frames(Provider::Gemini),
        R"({"type":"user_input","content":[{"type":"text","text":"Frame 1 of 2, t = 0.00 s"},)"
        R"({"type":"image","data":"SlBH","mime_type":"image/jpeg"},)"
        R"({"type":"text","text":"Frame 2 of 2, t = 2.50 s"},)"
        R"({"type":"image","data":"UE5H","mime_type":"image/jpeg"},)"
        R"({"type":"text","text":"Сделай как в записи"}]})");
    // Свой адрес — слова первыми.
    EXPECT_EQ(with_frames(Provider::Custom),
              R"({"role":"user","content":[{"type":"text","text":"Сделай как в записи"},)"
              R"({"type":"text","text":"Frame 1 of 2, t = 0.00 s"},)"
              R"({"type":"image_url","image_url":{"url":"data:image/jpeg;base64,SlBH"}},)"
              R"({"type":"text","text":"Frame 2 of 2, t = 2.50 s"},)"
              R"({"type":"image_url","image_url":{"url":"data:image/jpeg;base64,UE5H"}}]})");
}

// ---- Anthropic ----

TEST(AiProvider, AnthropicRequest) {
    const std::vector<OperationSpec> ops = scenario_operations();
    const HttpRequest r = build_request({.provider = Provider::Anthropic, .model = {}, .url = {}},
                                        "rules", ops, user_history(Provider::Anthropic));
    EXPECT_EQ(r.url, "https://api.anthropic.com/v1/messages");
    EXPECT_EQ(header(r, "anthropic-version"), "2026-10-21");
    EXPECT_EQ(header(r, "anthropic-beta"), "server-side-fallback-2026-07-01");
    EXPECT_EQ(r.key_header, "x-api-key");
    EXPECT_EQ(r.key_prefix, "");
    const Json body = body_of(r);
    EXPECT_EQ(body.string_at("model"), "claude-opus-5-5");
    EXPECT_EQ(body.string_at("system"), "rules");
    EXPECT_EQ(body.string_at("fallbacks"), "default");
    EXPECT_EQ(body.find("max_tokens")->as_int(), 16000);
    // Кэш запроса: следующее обращение круга читает всё до метки из кэша.
    EXPECT_EQ(write_json(*body.find("cache_control")), R"({"type":"ephemeral"})");
    ASSERT_EQ(body.find("tools")->items().size(), ops.size());
    const Json& tool = body.find("tools")->items().front();
    EXPECT_EQ(tool.string_at("name"), ops.front().name);
    EXPECT_EQ(*tool.find("input_schema"), ops.front().parameters);
    EXPECT_EQ(write_json(*body.find("messages")),
              R"([{"role":"user","content":[{"type":"text","text":"Сделай разминку"}]}])");
}

TEST(AiProvider, AnthropicFallbackOnlyForItsModels) {
    const HttpRequest r =
        build_request({.provider = Provider::Anthropic, .model = "claude-haiku-5-5", .url = {}},
                      "rules", {}, user_history(Provider::Anthropic));
    EXPECT_FALSE(header(r, "anthropic-beta").has_value());
    EXPECT_EQ(body_of(r).find("fallbacks"), nullptr);
}

constexpr std::string_view kAnthropicToolUse = R"({
  "id": "msg_01",
  "type": "message",
  "role": "assistant",
  "model": "claude-opus-5-5",
  "content": [
    {"type": "thinking", "thinking": "", "signature": "sig=="},
    {"type": "text", "text": "Добавлю этап."},
    {"type": "tool_use", "id": "toolu_1", "name": "add_stage", "input": {"options": {"size": 30}}},
    {"type": "tool_use", "id": "toolu_2", "name": "set_name", "input": {"name": "Разминка"}}
  ],
  "stop_reason": "tool_use",
  "stop_details": null,
  "usage": {"input_tokens": 1200, "cache_creation_input_tokens": 0,
            "cache_read_input_tokens": 300, "output_tokens": 150}
})";

TEST(AiProvider, AnthropicToolUse) {
    const ProviderReply r = parse_reply(Provider::Anthropic, 200, kAnthropicToolUse);
    ASSERT_TRUE(r.ok) << r.error;
    EXPECT_EQ(r.text, "Добавлю этап.");
    ASSERT_EQ(r.calls.size(), 2U);
    EXPECT_EQ(r.calls[0].id, "toolu_1");
    EXPECT_EQ(r.calls[0].name, "add_stage");
    EXPECT_EQ(write_json(r.calls[0].args), R"({"options":{"size":30}})");
    EXPECT_TRUE(r.calls[0].bad_args.empty());
    EXPECT_EQ(r.calls[1].name, "set_name");
    EXPECT_FALSE(r.truncated);
    EXPECT_EQ(r.tokens_in, 1500);
    EXPECT_EQ(r.tokens_out, 150);
    // В историю — ответ как пришёл, с блоком размышлений и подписью.
    ASSERT_EQ(r.history.size(), 1U);
    EXPECT_EQ(r.history[0].string_at("role"), "assistant");
    EXPECT_EQ(*r.history[0].find("content"), *json(kAnthropicToolUse).find("content"));
}

TEST(AiProvider, AnthropicEndTurnAndTruncated) {
    ProviderReply r = parse_reply(
        Provider::Anthropic, 200,
        R"({"content":[{"type":"text","text":"Готово"}],"stop_reason":"end_turn","usage":{"input_tokens":10,"output_tokens":2}})");
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.calls.empty());
    EXPECT_EQ(r.text, "Готово");
    r = parse_reply(Provider::Anthropic, 200,
                    R"({"content":[{"type":"text","text":"Сначала"}],"stop_reason":"max_tokens"})");
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.truncated);
}

TEST(AiProvider, AnthropicRefusalAndErrors) {
    ProviderReply r = parse_reply(
        Provider::Anthropic, 200,
        R"({"content":[],"stop_reason":"refusal","stop_details":{"type":"refusal","category":"cyber"}})");
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.error, "Модель отказалась выполнить запрос");
    r = parse_reply(
        Provider::Anthropic, 401,
        R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})");
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(r.error, "Ошибка поставщика (HTTP 401): invalid x-api-key");
    r = parse_reply(Provider::Anthropic, 502, "<html>Bad gateway</html>");
    EXPECT_EQ(r.error, "Ошибка поставщика (HTTP 502): без пояснения");
    r = parse_reply(Provider::Anthropic, 200, "{\"content\":");
    EXPECT_EQ(r.error, "Ответ поставщика не разобран");
    r = parse_reply(Provider::Anthropic, 200, R"({"content":"x"})");
    EXPECT_EQ(r.error, "Ответ поставщика не разобран");
}

TEST(AiProvider, AnthropicResults) {
    std::vector<Json> history;
    push_results(Provider::Anthropic, history,
                 results(ToolResult{.id = "toolu_1",
                                    .name = "add_stage",
                                    .reply = json(R"({"ok":true})"),
                                    .error = false},
                         ToolResult{.id = "toolu_2",
                                    .name = "set_name",
                                    .reply = json(R"({"error":"name is empty"})"),
                                    .error = true}));
    ASSERT_EQ(history.size(), 1U);
    EXPECT_EQ(write_json(history[0]),
              R"({"role":"user","content":[{"type":"tool_result","tool_use_id":"toolu_1",)"
              R"("content":"{\"ok\":true}"},{"type":"tool_result","tool_use_id":"toolu_2",)"
              R"("content":"{\"error\":\"name is empty\"}","is_error":true}]})");
}

// ---- OpenAI Responses ----

TEST(AiProvider, OpenAIRequest) {
    const std::vector<OperationSpec> ops = scenario_operations();
    const HttpRequest r = build_request({.provider = Provider::OpenAI, .model = {}, .url = {}},
                                        "rules", ops, user_history(Provider::OpenAI));
    EXPECT_EQ(r.url, "https://api.openai.com/v1/responses");
    EXPECT_EQ(r.key_header, "Authorization");
    EXPECT_EQ(r.key_prefix, "Bearer ");
    const Json body = body_of(r);
    EXPECT_EQ(body.string_at("model"), "gpt-6.1-sol");
    EXPECT_EQ(body.string_at("instructions"), "rules");
    EXPECT_EQ(body.find("store")->as_bool(), false);
    EXPECT_EQ(write_json(*body.find("include")), R"(["reasoning.encrypted_content"])");
    ASSERT_EQ(body.find("tools")->items().size(), ops.size());
    const Json& tool = body.find("tools")->items().front();
    EXPECT_EQ(tool.string_at("type"), "function");
    EXPECT_EQ(tool.string_at("name"), ops.front().name);
    EXPECT_EQ(tool.find("strict")->as_bool(), false);
    EXPECT_EQ(write_json(*body.find("input")), R"([{"role":"user","content":"Сделай разминку"}])");
}

constexpr std::string_view kOpenAIToolCall = R"({
  "id": "resp_1",
  "object": "response",
  "status": "completed",
  "error": null,
  "incomplete_details": null,
  "output": [
    {"type": "reasoning", "id": "rs_1", "summary": [], "encrypted_content": "gAAA"},
    {"type": "function_call", "id": "fc_1", "call_id": "call_1", "name": "set_condition",
     "arguments": "{\"stage\":1,\"accuracy\":80}", "status": "completed"},
    {"type": "function_call", "id": "fc_2", "call_id": "call_2", "name": "set_name",
     "arguments": "{\"name\":", "status": "completed"}
  ],
  "usage": {"input_tokens": 900, "output_tokens": 120, "total_tokens": 1020,
            "input_tokens_details": {"cached_tokens": 0},
            "output_tokens_details": {"reasoning_tokens": 64}}
})";

TEST(AiProvider, OpenAIFunctionCalls) {
    const ProviderReply r = parse_reply(Provider::OpenAI, 200, kOpenAIToolCall);
    ASSERT_TRUE(r.ok) << r.error;
    ASSERT_EQ(r.calls.size(), 2U);
    EXPECT_EQ(r.calls[0].id, "call_1");
    EXPECT_EQ(write_json(r.calls[0].args), R"({"stage":1,"accuracy":80})");
    EXPECT_TRUE(r.calls[0].bad_args.empty());
    // Параметры — не JSON: ошибка модели, а не разговору.
    EXPECT_TRUE(r.calls[1].bad_args.starts_with("arguments are not valid JSON"))
        << r.calls[1].bad_args;
    EXPECT_EQ(r.tokens_in, 900);
    EXPECT_EQ(r.tokens_out, 120);
    // Все элементы ответа, с зашифрованными размышлениями, — в историю.
    ASSERT_EQ(r.history.size(), 3U);
    EXPECT_EQ(r.history[0], json(kOpenAIToolCall).find("output")->items()[0]);
}

TEST(AiProvider, OpenAIMessageIncompleteAndFailed) {
    ProviderReply r = parse_reply(
        Provider::OpenAI, 200,
        R"({"status":"incomplete","incomplete_details":{"reason":"max_output_tokens"},"output":[{"type":"message","role":"assistant","content":[{"type":"output_text","text":"Почти"}]}]})");
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.text, "Почти");
    EXPECT_TRUE(r.truncated);
    r = parse_reply(
        Provider::OpenAI, 200,
        R"({"status":"completed","output":[{"type":"message","role":"assistant","content":[{"type":"refusal","refusal":"no"}]}]})");
    EXPECT_EQ(r.error, "Модель отказалась выполнить запрос");
    r = parse_reply(
        Provider::OpenAI, 200,
        R"({"status":"failed","error":{"code":"server_error","message":"boom"},"output":[]})");
    EXPECT_EQ(r.error, "Поставщик не выполнил запрос: boom");
    r = parse_reply(Provider::OpenAI, 429,
                    R"({"error":{"message":"Rate limit reached","type":"requests"}})");
    EXPECT_EQ(r.error, "Ошибка поставщика (HTTP 429): Rate limit reached");
}

TEST(AiProvider, OpenAIResults) {
    std::vector<Json> history;
    push_results(Provider::OpenAI, history,
                 results(ToolResult{.id = "call_1",
                                    .name = "set_condition",
                                    .reply = json(R"({"ok":true})"),
                                    .error = false}));
    ASSERT_EQ(history.size(), 1U);
    EXPECT_EQ(write_json(history[0]),
              R"({"type":"function_call_output","call_id":"call_1","output":"{\"ok\":true}"})");
}

// ---- Gemini Interactions ----

TEST(AiProvider, GeminiRequest) {
    const std::vector<OperationSpec> ops = scenario_operations();
    const HttpRequest r = build_request({.provider = Provider::Gemini, .model = {}, .url = {}},
                                        "rules", ops, user_history(Provider::Gemini));
    EXPECT_EQ(r.url, "https://generativelanguage.googleapis.com/v1beta/interactions");
    EXPECT_EQ(r.key_header, "x-goog-api-key");
    EXPECT_EQ(r.key_prefix, "");
    const Json body = body_of(r);
    EXPECT_EQ(body.string_at("model"), "gemini-3.8-flash");
    EXPECT_EQ(body.string_at("system_instruction"), "rules");
    EXPECT_EQ(body.find("store")->as_bool(), false);
    EXPECT_EQ(body.find("tools")->items().front().string_at("type"), "function");
    EXPECT_EQ(write_json(*body.find("input")),
              R"([{"type":"user_input","content":[{"type":"text","text":"Сделай разминку"}]}])");
}

constexpr std::string_view kGeminiCall = R"({
  "id": "v1_abc",
  "model": "gemini-3.8-flash",
  "object": "interaction",
  "status": "requires_action",
  "steps": [
    {"type": "thought", "signature": "c2ln"},
    {"type": "function_call", "id": "gth1", "name": "move_stage", "arguments": {"stage": 2, "to": 1}},
    {"type": "function_call", "id": "gth2", "name": "get_scenario"}
  ],
  "usage": {"total_input_tokens": 100, "total_output_tokens": 25, "total_thought_tokens": 40,
            "total_tokens": 165, "total_tool_use_tokens": 0}
})";

TEST(AiProvider, GeminiFunctionCalls) {
    const ProviderReply r = parse_reply(Provider::Gemini, 200, kGeminiCall);
    ASSERT_TRUE(r.ok) << r.error;
    ASSERT_EQ(r.calls.size(), 2U);
    EXPECT_EQ(r.calls[0].id, "gth1");
    EXPECT_EQ(write_json(r.calls[0].args), R"({"stage":2,"to":1})");
    EXPECT_EQ(r.calls[1].args.kind(), Json::Kind::Object);
    EXPECT_EQ(r.tokens_in, 100);
    EXPECT_EQ(r.tokens_out, 65);
    ASSERT_EQ(r.history.size(), 3U);
    EXPECT_EQ(r.history[0].string_at("signature"), "c2ln");
}

TEST(AiProvider, GeminiOutputAndErrors) {
    ProviderReply r = parse_reply(
        Provider::Gemini, 200,
        R"({"status":"incomplete","steps":[{"type":"model_output","content":[{"type":"text","text":"Сделал"}]}]})");
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.text, "Сделал");
    EXPECT_TRUE(r.truncated);
    r = parse_reply(
        Provider::Gemini, 400,
        R"({"error":{"code":400,"message":"API key not valid","status":"INVALID_ARGUMENT"}})");
    EXPECT_EQ(r.error, "Ошибка поставщика (HTTP 400): API key not valid");
}

TEST(AiProvider, GeminiResults) {
    std::vector<Json> history;
    push_results(
        Provider::Gemini, history,
        results(ToolResult{
            .id = "gth1", .name = "move_stage", .reply = json(R"({"error":"x"})"), .error = true}));
    ASSERT_EQ(history.size(), 1U);
    EXPECT_EQ(write_json(history[0]),
              R"({"type":"function_result","name":"move_stage","call_id":"gth1",)"
              R"("result":[{"type":"text","text":"{\"error\":\"x\"}"}],"is_error":true})");
}

// ---- Свой адрес: Chat Completions ----

TEST(AiProvider, CustomRequest) {
    const std::vector<OperationSpec> ops = scenario_operations();
    for (const auto& [base, url] : std::initializer_list<std::pair<const char*, const char*>>{
             {"http://localhost:11434/v1", "http://localhost:11434/v1/chat/completions"},
             {"https://openrouter.ai/api/v1/", "https://openrouter.ai/api/v1/chat/completions"},
             {"http://127.0.0.1:1234/v1/chat/completions",
              "http://127.0.0.1:1234/v1/chat/completions"}}) {
        const HttpRequest r =
            build_request({.provider = Provider::Custom, .model = "qwen3", .url = base}, "rules",
                          ops, user_history(Provider::Custom));
        EXPECT_EQ(r.url, url);
        EXPECT_EQ(r.key_header, "Authorization");
        const Json body = body_of(r);
        EXPECT_EQ(body.string_at("model"), "qwen3");
        EXPECT_EQ(
            write_json(*body.find("messages")),
            R"([{"role":"system","content":"rules"},{"role":"user","content":"Сделай разминку"}])");
        const Json& tool = body.find("tools")->items().front();
        EXPECT_EQ(tool.string_at("type"), "function");
        EXPECT_EQ(tool.find("function")->string_at("name"), ops.front().name);
    }
}

TEST(AiProvider, CustomToolCalls) {
    const ProviderReply r = parse_reply(Provider::Custom, 200, R"({
      "choices": [{"index": 0, "finish_reason": "tool_calls", "message": {
        "role": "assistant", "content": null,
        "tool_calls": [{"id": "call_a", "type": "function",
                        "function": {"name": "remove_stage", "arguments": "{\"stage\":2}"}}]}}],
      "usage": {"prompt_tokens": 500, "completion_tokens": 30, "total_tokens": 530}})");
    ASSERT_TRUE(r.ok) << r.error;
    ASSERT_EQ(r.calls.size(), 1U);
    EXPECT_EQ(r.calls[0].id, "call_a");
    EXPECT_EQ(r.calls[0].name, "remove_stage");
    EXPECT_EQ(write_json(r.calls[0].args), R"({"stage":2})");
    EXPECT_TRUE(r.text.empty());
    EXPECT_EQ(r.tokens_in, 500);
    EXPECT_EQ(r.tokens_out, 30);
    ASSERT_EQ(r.history.size(), 1U);
    EXPECT_EQ(r.history[0].string_at("role"), "assistant");
    const ProviderReply cut = parse_reply(
        Provider::Custom, 200,
        R"({"choices":[{"finish_reason":"length","message":{"role":"assistant","content":"Обре"}}]})");
    ASSERT_TRUE(cut.ok);
    EXPECT_TRUE(cut.truncated);
    EXPECT_EQ(parse_reply(Provider::Custom, 200, R"({"choices":[]})").error,
              "Ответ поставщика не разобран");
}

TEST(AiProvider, CustomResults) {
    std::vector<Json> history;
    push_results(Provider::Custom, history,
                 results(ToolResult{.id = "call_a",
                                    .name = "remove_stage",
                                    .reply = json(R"({"ok":true})"),
                                    .error = false}));
    ASSERT_EQ(history.size(), 1U);
    EXPECT_EQ(write_json(history[0]),
              R"({"role":"tool","tool_call_id":"call_a","content":"{\"ok\":true}"})");
}

TEST(AiProvider, ErrorsInEnglish) {
    set_lang(Lang::En);
    const ProviderReply r = parse_reply(Provider::OpenAI, 500, "");
    set_lang(Lang::Ru);
    EXPECT_EQ(r.error, "Provider error (HTTP 500): no details");
}

}  // namespace
}  // namespace aim::core
