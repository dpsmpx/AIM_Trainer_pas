#pragma once

// Агент конструктора (D-74, D-98): запрос игрока и сценарий — модели, её
// вызовы операций — над черновиком (ScenarioEdit), итоги — обратно, по
// кругу, пока модель не ответит словами или не кончится предел обращений.
// Без сети и часов: запрос к поставщику отдаёт request(), ответ принимает
// answer(); HTTP и ключ — платформа, счёт за день — программа (AiUsage).

#include <array>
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

/// Запись игры для модели (D-99): игра, отрезок и его кадры. Имени и пути
/// файла, начала отрезка в записи и звука здесь нет — они не уходят.
struct VideoBrief {
    std::string game;
    double length_s = 0.0;            ///< длина отрезка, с
    std::vector<std::string> frames;  ///< JPEG поровну по отрезку
};
/// Кадры с подписями «Frame 2 of 10, t = 0.50 s» — время от начала отрезка.
std::vector<ImagePart> video_images(const VideoBrief& video);

/// Первое сообщение модели: запрос игрока, игра и отрезок записи, если
/// есть, и сценарий в JSON.
std::string first_message(std::string_view request, const ScenarioDraft& scenario,
                          const VideoBrief* video = nullptr);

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
    /// Кадры записи video — в первом сообщении, правила — с добавкой для
    /// записи.
    Agent(ProviderSettings settings, ScenarioDraft scenario, std::string_view request,
          int calls_left, const VideoBrief* video = nullptr);

    [[nodiscard]] State state() const { return state_; }
    [[nodiscard]] const ProviderSettings& settings() const { return settings_; }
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

/// «Запросов в день» (D-98): по умолчанию, границы и шаг «−»/«+».
inline constexpr int kDefaultAiRequestsPerDay = 30;
inline constexpr int kMinAiRequestsPerDay = 5;
inline constexpr int kMaxAiRequestsPerDay = 1000;
inline constexpr int kAiRequestsStep = 5;
/// Модель — не длиннее, знаков; адрес своего — не длиннее.
inline constexpr int kMaxModelChars = 100;
inline constexpr int kMaxUrlChars = 300;
/// Путь к ffmpeg (D-99) — не длиннее, знаков UTF-8.
inline constexpr int kMaxFfmpegPathChars = 260;

/// Расход за день и всего: обращения к модели и токены по ответам
/// поставщика (цен программа не знает).
struct AiUsage {
    LocalTime day;  ///< день счёта: часы, минуты и секунды — нули
    int requests = 0;
    long long tokens_day = 0;
    long long tokens_total = 0;

    friend bool operator==(const AiUsage&, const AiUsage&) = default;
};
/// Настройки нейросети у компьютера (aim_trainer.ini, D-98): поставщик,
/// модель каждого, адрес своего, «Запросов в день» и расход. Ключа здесь
/// нет — он в системном хранилище (platform/key_store.h).
struct AiSettings {
    Provider provider = Provider::Anthropic;
    std::array<std::string, kProviderCount> models;  ///< пусто — default_model
    std::string url;                                 ///< адрес своего (Provider::Custom)
    int requests_per_day = kDefaultAiRequestsPerDay;
    AiUsage usage;
    std::string ffmpeg;  ///< путь к ffmpeg игрока (D-99); пусто — ffmpeg из PATH

    friend bool operator==(const AiSettings&, const AiSettings&) = default;
};
/// Чем запускать ffmpeg: путь из настроек или имя в PATH.
std::string ffmpeg_command(const AiSettings& s);
/// Путь к ffmpeg годится: не пуст, без управляющих знаков, не длиннее
/// kMaxFfmpegPathChars.
bool ffmpeg_path_valid(std::string_view path);
/// Поставщик и модель запроса из настроек.
ProviderSettings provider_settings(const AiSettings& s);
/// «Запросов в день» на delta шагов в границах.
void step_ai_limit(AiSettings& s, int delta);
/// Модель и адрес — видимые знаки ASCII без пробелов, не длиннее
/// kMaxModelChars и kMaxUrlChars: так их можно вписать в запрос.
bool model_valid(std::string_view model);
bool url_text_valid(std::string_view url);

/// Новый день now — счёт за день с нуля; всего — как было.
void roll_day(AiUsage& usage, const LocalTime& now);
/// Обращений ещё можно сегодня при пределе limit.
int requests_left(const AiUsage& usage, int limit);

}  // namespace aim::core
