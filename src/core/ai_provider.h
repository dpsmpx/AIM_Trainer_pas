#pragma once

// Поставщики нейросети (D-98): Anthropic, OpenAI, Google Gemini и свой
// адрес с API как у OpenAI. Адаптер поставщика собирает HTTP-запрос из
// правил, операций и истории разговора и разбирает ответ — без сети и
// без ключа: ключ подставляет платформа в заголовок key_header. История —
// элементы в формате поставщика, ответы модели — как пришли (думающие
// модели требуют вернуть свои блоки без правки). Форматы сверены по
// документации поставщиков — docs/ARCHITECTURE.md, §2.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json.h"
#include "core/scenario_ops.h"

namespace aim::core {

enum class Provider : std::uint8_t { Anthropic, OpenAI, Gemini, Custom };
inline constexpr int kProviderCount = 4;

/// Слово поставщика в файле настроек и обратно.
std::string_view provider_word(Provider p);
std::optional<Provider> parse_provider(std::string_view word);
/// Имя поставщика для игрока (имена фирм не переводятся; свой адрес — на
/// языке интерфейса).
std::string provider_title(Provider p);
/// Модель по умолчанию; у своего адреса — нет (вписывает игрок).
std::string_view default_model(Provider p);

/// Что выбрал игрок: поставщик, модель и адрес своего.
struct ProviderSettings {
    Provider provider = Provider::Anthropic;
    std::string model;  ///< пусто — default_model
    std::string url;  ///< свой адрес: начало API, например http://localhost:11434/v1

    friend bool operator==(const ProviderSettings&, const ProviderSettings&) = default;
};
/// Модель запроса: выбранная или по умолчанию.
std::string model_of(const ProviderSettings& s);

/// Адрес годится: https://…, а http:// — только на этот компьютер
/// (localhost, 127.0.0.1, [::1]): незашифрованным запрос не уходит в сеть.
bool url_allowed(std::string_view url);

/// Ключ API — не длиннее, байт (столько берёт диспетчер учётных данных
/// Windows).
inline constexpr std::size_t kMaxApiKeyBytes = 512;
/// Ключ годится в заголовок: видимые знаки ASCII без пробелов, не длиннее
/// kMaxApiKeyBytes — перевод строки не допишет в запрос своих заголовков.
bool api_key_valid(std::string_view key);

/// HTTP-запрос к поставщику без ключа: ключ — заголовком key_header со
/// словом key_prefix перед ним (у своего адреса пустой ключ — без
/// заголовка).
struct HttpRequest {
    std::string url;
    std::vector<std::pair<std::string, std::string>> headers;
    std::string body;
    std::string key_header;
    std::string key_prefix;
};

/// Вызов операции моделью.
struct ToolCall {
    std::string id;
    std::string name;
    Json args;
    /// Параметры не разобраны (у OpenAI они — строка JSON): ошибка для
    /// модели, операция не выполняется.
    std::string bad_args;
};

/// Итог операции — модели.
struct ToolResult {
    std::string id;
    std::string name;
    Json reply;
    bool error = false;
};

/// Изображение для модели (D-99): подпись перед ним и JPEG.
struct ImagePart {
    std::string label;
    std::string jpeg;
};
/// Base64 (RFC 4648, с «=» в конце): так изображения идут в запросе.
std::string base64(std::string_view bytes);

/// Разобранный ответ поставщика.
struct ProviderReply {
    bool ok = false;  ///< ответ модели; нет — error
    /// Ошибка для игрока на его языке; от поставщика — с его текстом.
    std::string error;
    std::string text;  ///< слова модели игроку
    std::vector<ToolCall> calls;
    /// Ответ модели в формате поставщика — в историю как есть.
    std::vector<Json> history;
    /// Модели не хватило места на ответ: он обрезан.
    bool truncated = false;
    long long tokens_in = 0;
    long long tokens_out = 0;
};

/// Запрос к модели: правила, операции, история разговора.
HttpRequest build_request(const ProviderSettings& s, std::string_view instructions,
                          const std::vector<OperationSpec>& operations,
                          const std::vector<Json>& history);
/// Ответ поставщика: HTTP-статус и тело.
ProviderReply parse_reply(Provider p, int status, std::string_view body);
/// Слова игрока — в историю. images — изображения одним сообщением с
/// ними, каждое после своей подписи: перед словами (так советует справка
/// Anthropic), у своего адреса — после них (так советует OpenRouter).
void push_user_text(Provider p, std::vector<Json>& history, std::string_view text,
                    const std::vector<ImagePart>& images = {});
/// Итоги операций — в историю, все одним сообщением.
void push_results(Provider p, std::vector<Json>& history, const std::vector<ToolResult>& results);

}  // namespace aim::core
