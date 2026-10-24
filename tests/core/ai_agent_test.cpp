// Агент конструктора (D-98): круг «модель → операции → модель» на ответах
// по образцам справки поставщиков, без сети.

#include "core/ai_agent.h"

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <utility>

namespace aim::core {
namespace {

ScenarioDraft draft() {
    ScenarioDraft d;
    d.name = "Классика";
    return d;
}

Json body_of(const HttpRequest& r) {
    std::optional<Json> j = parse_json(r.body);
    if (!j) {
        ADD_FAILURE() << r.body;
        return Json{};
    }
    return std::move(*j);
}

Json parsed(std::string_view text) {
    std::optional<Json> j = parse_json(text);
    if (!j) {
        ADD_FAILURE() << text;
        return Json{};
    }
    return std::move(*j);
}

ProviderSettings anthropic() {
    return {.provider = Provider::Anthropic, .model = {}, .url = {}};
}

constexpr std::string_view kCallTwoOps = R"({
  "content": [
    {"type": "thinking", "thinking": "", "signature": "sig=="},
    {"type": "tool_use", "id": "toolu_1", "name": "add_stage",
     "input": {"options": {"stimulus": "screen"}}},
    {"type": "tool_use", "id": "toolu_2", "name": "set_condition",
     "input": {"stage": 1, "accuracy": 82}}
  ],
  "stop_reason": "tool_use",
  "usage": {"input_tokens": 1000, "output_tokens": 100}
})";

constexpr std::string_view kEndTurn = R"({
  "content": [{"type": "text", "text": "Добавил этап на цвет и условие точности."}],
  "stop_reason": "end_turn",
  "usage": {"input_tokens": 1400, "output_tokens": 30}
})";

TEST(AiAgent, FirstMessage) {
    const std::string text = first_message("Сделай сложнее", draft());
    EXPECT_TRUE(text.starts_with("Сделай сложнее\n\nCurrent scenario (JSON):\n")) << text;
    EXPECT_NE(text.find(write_json(scenario_json(draft()))), std::string::npos);
}

TEST(AiAgent, VideoBriefWithoutFileDetails) {
    const VideoBrief video{.game = "CS2", .length_s = 5.0, .frames = {"a", "b", "c", "d"}};
    const std::vector<ImagePart> images = video_images(video);
    ASSERT_EQ(images.size(), 4U);
    EXPECT_EQ(images.front().label, "Frame 1 of 4, t = 0.00 s");
    EXPECT_EQ(images.back().label, "Frame 4 of 4, t = 3.75 s");
    EXPECT_EQ(images.back().jpeg, "d");
    const std::string text = first_message("Как на кадрах", draft(), &video);
    EXPECT_TRUE(
        text.starts_with("Как на кадрах\n\nGame: CS2\n\nClip: 5.0 s, 4 frames, one every "
                         "1.25 s.\n\nCurrent scenario (JSON):\n"))
        << text;
    // Без запроса и игры — без пустых строк в начале.
    const VideoBrief bare{.game = {}, .length_s = 2.0, .frames = {"a", "b"}};
    EXPECT_TRUE(first_message("", draft(), &bare).starts_with("Clip: 2.0 s, 2 frames"));
}

TEST(AiAgent, VideoGoesWithRulesAndFrames) {
    const VideoBrief video{.game = "CS2", .length_s = 1.0, .frames = {"JPG", "PNG"}};
    const Agent agent(anthropic(), draft(), "Как на кадрах", 30, &video);
    ASSERT_EQ(agent.state(), Agent::State::Waiting);
    const Json body = body_of(agent.request());
    EXPECT_EQ(body.string_at("system"), scenario_instructions() + video_instructions());
    const Json& content = *body.find("messages")->items().front().find("content");
    // Подпись и кадр дважды, затем слова.
    ASSERT_EQ(content.items().size(), 5U);
    EXPECT_EQ(content.items()[1].string_at("type"), "image");
    EXPECT_EQ(content.items()[4].string_at("type"), "text");
    // Без записи — правила без добавки.
    const Agent plain(anthropic(), draft(), "Сделай сложнее", 30);
    EXPECT_EQ(body_of(plain.request()).string_at("system"), scenario_instructions());
}

TEST(AiAgent, LoopUntilAnswer) {
    Agent agent(anthropic(), draft(), "Добавь этап на цвет и условие 80 %", 30);
    ASSERT_EQ(agent.state(), Agent::State::Waiting);
    EXPECT_EQ(agent.calls(), 1);
    // Первый запрос: правила, операции и запрос игрока со сценарием.
    Json body = body_of(agent.request());
    EXPECT_EQ(body.string_at("system"), scenario_instructions());
    EXPECT_EQ(body.find("tools")->items().size(), scenario_operations().size());
    ASSERT_EQ(body.find("messages")->items().size(), 1U);

    agent.answer(200, kCallTwoOps);
    ASSERT_EQ(agent.state(), Agent::State::Waiting);
    EXPECT_EQ(agent.calls(), 2);
    // Операции выполнены над черновиком, план — две строки.
    EXPECT_EQ(agent.edit().draft().stages.size(), 2U);
    EXPECT_EQ(agent.edit().draft().stages[1].variants[0].stimulus, Stimulus::Screen);
    EXPECT_EQ(agent.edit().draft().stages[0].pass_accuracy, 80);
    EXPECT_EQ(agent.edit().plan().size(), 2U);
    // Второй запрос: ответ модели как пришёл и оба итога одним сообщением.
    body = body_of(agent.request());
    const Json& messages = *body.find("messages");
    ASSERT_EQ(messages.items().size(), 3U);
    EXPECT_EQ(*messages.items()[1].find("content"), *parsed(kCallTwoOps).find("content"));
    const Json& results = *messages.items()[2].find("content");
    ASSERT_EQ(results.items().size(), 2U);
    EXPECT_EQ(results.items()[0].string_at("tool_use_id"), "toolu_1");
    EXPECT_EQ(results.items()[1].string_at("tool_use_id"), "toolu_2");
    EXPECT_EQ(results.items()[1].find("is_error"), nullptr);

    agent.answer(200, kEndTurn);
    EXPECT_EQ(agent.state(), Agent::State::Done);
    EXPECT_EQ(agent.reply(), "Добавил этап на цвет и условие точности.");
    EXPECT_TRUE(agent.error().empty());
    EXPECT_TRUE(agent.notes().empty());
    EXPECT_EQ(agent.calls(), 2);
    EXPECT_EQ(agent.tokens_in(), 2400);
    EXPECT_EQ(agent.tokens_out(), 130);
    EXPECT_TRUE(agent.edit().changed());
    EXPECT_EQ(agent.edit().base(), draft());
    // После конца ответы не принимаются.
    agent.answer(200, kCallTwoOps);
    EXPECT_EQ(agent.state(), Agent::State::Done);
    EXPECT_EQ(agent.edit().draft().stages.size(), 2U);
}

TEST(AiAgent, OperationErrorGoesToModel) {
    Agent agent(anthropic(), draft(), "Удали этап", 30);
    agent.answer(200, R"({"content":[{"type":"tool_use","id":"t1","name":"remove_stage",
                          "input":{"stage":1}}],"stop_reason":"tool_use"})");
    ASSERT_EQ(agent.state(), Agent::State::Waiting);
    EXPECT_EQ(agent.edit().draft(), draft());
    EXPECT_TRUE(agent.edit().plan().empty());
    const Json body = body_of(agent.request());
    const Json& result = body.find("messages")->items().back().find("content")->items().front();
    EXPECT_EQ(result.find("is_error")->as_bool(), true);
    EXPECT_EQ(result.string_at("content"), R"({"error":"the only stage cannot be removed"})");
}

TEST(AiAgent, BadArgumentsNotApplied) {
    Agent agent({.provider = Provider::OpenAI, .model = {}, .url = {}}, draft(), "Имя", 30);
    agent.answer(200, R"({"status":"completed","output":[
        {"type":"function_call","call_id":"c1","name":"set_name","arguments":"{\"name\":"}]})");
    ASSERT_EQ(agent.state(), Agent::State::Waiting);
    EXPECT_EQ(agent.edit().draft().name, "Классика");
    const Json body = body_of(agent.request());
    const Json& output = body.find("input")->items().back();
    EXPECT_EQ(output.string_at("type"), "function_call_output");
    EXPECT_NE(output.string_at("output").value_or("").find("arguments are not valid JSON"),
              std::string::npos);
}

TEST(AiAgent, CallLimit) {
    // Обращений на сегодня — одно: операции выполнены, модель больше не
    // спрашиваем.
    Agent agent(anthropic(), draft(), "Добавь этап", 1);
    agent.answer(200, kCallTwoOps);
    EXPECT_EQ(agent.state(), Agent::State::Done);
    EXPECT_EQ(agent.calls(), 1);
    EXPECT_EQ(agent.edit().plan().size(), 2U);
    ASSERT_EQ(agent.notes().size(), 1U);
    EXPECT_EQ(agent.notes()[0], "Обращения к модели на этот запрос кончились — правка остановлена");
    // На один запрос — не больше kMaxModelCalls, сколько бы ни осталось на день.
    Agent busy(anthropic(), draft(), "Добавь этап", 1000);
    for (int i = 0; i < 20 && busy.state() == Agent::State::Waiting; ++i)
        busy.answer(200, R"({"content":[{"type":"tool_use","id":"t","name":"get_scenario",
                             "input":{}}],"stop_reason":"tool_use"})");
    EXPECT_EQ(busy.state(), Agent::State::Done);
    EXPECT_EQ(busy.calls(), kMaxModelCalls);
}

TEST(AiAgent, NoRequestsLeft) {
    const Agent agent(anthropic(), draft(), "Добавь этап", 0);
    EXPECT_EQ(agent.state(), Agent::State::Failed);
    EXPECT_EQ(agent.calls(), 0);
    EXPECT_EQ(agent.error(), "Запросы к нейросети на сегодня кончились");
}

TEST(AiAgent, ProviderAndNetworkErrors) {
    Agent agent(anthropic(), draft(), "Добавь этап", 30);
    agent.answer(
        401,
        R"({"type":"error","error":{"type":"authentication_error","message":"invalid x-api-key"}})");
    EXPECT_EQ(agent.state(), Agent::State::Failed);
    EXPECT_EQ(agent.error(), "Ошибка поставщика (HTTP 401): invalid x-api-key");
    EXPECT_FALSE(agent.edit().changed());
    Agent offline(anthropic(), draft(), "Добавь этап", 30);
    offline.fail("нет сети");
    EXPECT_EQ(offline.state(), Agent::State::Failed);
    EXPECT_EQ(offline.error(), "нет сети");
    // После ошибки ответ не принимается.
    offline.answer(200, kEndTurn);
    EXPECT_TRUE(offline.reply().empty());
}

TEST(AiAgent, TruncatedNote) {
    Agent agent({.provider = Provider::Gemini, .model = {}, .url = {}}, draft(), "?", 30);
    agent.answer(200, R"({"status":"incomplete","steps":[{"type":"model_output",
                          "content":[{"type":"text","text":"Мож"}]}]})");
    EXPECT_EQ(agent.state(), Agent::State::Done);
    EXPECT_EQ(agent.reply(), "Мож");
    ASSERT_EQ(agent.notes().size(), 1U);
    EXPECT_EQ(agent.notes()[0], "Ответ модели обрезан: ей не хватило места");
}

TEST(AiAgent, CustomProviderLoop) {
    Agent agent(
        {.provider = Provider::Custom, .model = "qwen3", .url = "http://localhost:11434/v1"},
        draft(), "Переименуй в Флик", 30);
    EXPECT_EQ(agent.request().url, "http://localhost:11434/v1/chat/completions");
    agent.answer(200, R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant",
        "content":null,"tool_calls":[{"id":"c1","type":"function",
        "function":{"name":"set_name","arguments":"{\"name\":\"Флик\"}"}}]}}]})");
    ASSERT_EQ(agent.state(), Agent::State::Waiting);
    EXPECT_EQ(agent.edit().draft().name, "Флик");
    agent.answer(200, R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant",
        "content":"Готово"}}]})");
    EXPECT_EQ(agent.state(), Agent::State::Done);
    EXPECT_EQ(agent.reply(), "Готово");
    EXPECT_EQ(agent.edit().plan(), std::vector<std::string>{"Имя: Флик"});
}

TEST(AiAgent, UsageDay) {
    AiUsage usage;
    roll_day(usage, {.year = 2026, .month = 10, .day = 24, .hour = 9, .minute = 5, .second = 1});
    EXPECT_EQ(
        usage.day,
        (LocalTime{.year = 2026, .month = 10, .day = 24, .hour = 0, .minute = 0, .second = 0}));
    usage.requests = 28;
    usage.tokens_day = 5000;
    usage.tokens_total = 9000;
    EXPECT_EQ(requests_left(usage, 30), 2);
    // Тот же день — счёт тот же.
    roll_day(usage, {.year = 2026, .month = 10, .day = 24, .hour = 23, .minute = 59, .second = 59});
    EXPECT_EQ(usage.requests, 28);
    // Новый день — с нуля, всего — как было.
    roll_day(usage, {.year = 2026, .month = 10, .day = 25, .hour = 0, .minute = 0, .second = 1});
    EXPECT_EQ(usage.requests, 0);
    EXPECT_EQ(usage.tokens_day, 0);
    EXPECT_EQ(usage.tokens_total, 9000);
    EXPECT_EQ(requests_left(usage, 30), 30);
    usage.requests = 40;
    EXPECT_EQ(requests_left(usage, 30), 0);
}

}  // namespace
}  // namespace aim::core
