#pragma once

// Агент конструктора (D-74, D-98): запрос игрока и сценарий — модели, её
// вызовы операций — над черновиком (ScenarioEdit), итоги — обратно, по
// кругу, пока модель не ответит словами или не кончится предел обращений.
// Без сети и часов: запрос к поставщику отдаёт request(), ответ принимает
// answer(); HTTP и ключ — платформа, счёт за день — программа (AiUsage).

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/ai_provider.h"
#include "core/json.h"
#include "core/scenario_ops.h"
#include "core/time.h"

namespace aim::core {

/// Обращений к модели на один запрос игрока — не больше: модель, которая
/// правит по одной опции, не съест «Запросов в день».
inline constexpr int kMaxModelCalls = 8;

/// Первое сообщение модели: запрос игрока и сценарий в JSON.
std::string first_message(std::string_view request, const ScenarioDraft& scenario);

class Agent {
public:
    enum class State : std::uint8_t {
        Waiting,  ///< ждёт ответа на request()
        Done,     ///< модель ответила; план — edit().plan()
        Failed,   ///< прервано: error()
    };

    /// Разговор о сценарии scenario по запросу игрока request; calls_left —
    /// сколько обращений ещё можно сегодня («Запросов в день»). Нельзя ни
    /// одного — сразу Failed.
    Agent(ProviderSettings settings, ScenarioDraft scenario, std::string_view request,
          int calls_left);

    [[nodiscard]] State state() const { return state_; }
    /// Запрос к модели, пока state() — Waiting.
    [[nodiscard]] const HttpRequest& request() const { return request_; }
    /// Ответ поставщика на request(): HTTP-статус и тело.
    void answer(int status, std::string_view body);
    /// Запрос не дошёл до поставщика (сеть, адрес): what — игроку.
    void fail(std::string what);

    [[nodiscard]] const ScenarioEdit& edit() const { return edit_; }
    /// Слова модели игроку по порядку ответов.
    [[nodiscard]] const std::string& reply() const { return reply_; }
    /// Почему прервано; не прервано — пусто.
    [[nodiscard]] const std::string& error() const { return error_; }
    /// Пометки игроку: ответ обрезан, обращения кончились.
    [[nodiscard]] const std::vector<std::string>& notes() const { return notes_; }
    /// Обращений к модели: каждый отданный request().
    [[nodiscard]] int calls() const { return calls_; }
    [[nodiscard]] long long tokens_in() const { return tokens_in_; }
    [[nodiscard]] long long tokens_out() const { return tokens_out_; }

private:
    void ask();

    ProviderSettings settings_;
    ScenarioEdit edit_;
    std::vector<OperationSpec> operations_;
    std::string instructions_;
    std::vector<Json> history_;
    HttpRequest request_;
    State state_ = State::Waiting;
    std::string reply_;
    std::string error_;
    std::vector<std::string> notes_;
    int limit_ = 0;
    int calls_ = 0;
    long long tokens_in_ = 0;
    long long tokens_out_ = 0;
};

/// «Запросов в день» (D-98): по умолчанию и границы настройки.
inline constexpr int kDefaultAiRequestsPerDay = 30;
inline constexpr int kMinAiRequestsPerDay = 1;
inline constexpr int kMaxAiRequestsPerDay = 1000;

/// Расход за день и всего: обращения к модели и токены по ответам
/// поставщика (цен программа не знает).
struct AiUsage {
    LocalTime day;  ///< день счёта: часы, минуты и секунды — нули
    int requests = 0;
    long long tokens_day = 0;
    long long tokens_total = 0;

    friend bool operator==(const AiUsage&, const AiUsage&) = default;
};
/// Новый день now — счёт за день с нуля; всего — как было.
void roll_day(AiUsage& usage, const LocalTime& now);
/// Обращений ещё можно сегодня при пределе limit.
int requests_left(const AiUsage& usage, int limit);

}  // namespace aim::core
