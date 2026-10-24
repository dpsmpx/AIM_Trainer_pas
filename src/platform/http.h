#pragma once

// HTTPS к поставщику нейросети (D-98) в своём потоке: окно не ждёт сети.
// Windows — WinHTTP; Linux — системная libcurl, подгружается при первом
// запросе (dlopen): в сборке её нет. Ключ игрока — только здесь, в
// заголовке запроса (core::HttpRequest::key_header); в журнал не пишется.

#include <atomic>
#include <cstddef>
#include <memory>
#include <string>
#include <thread>

#include "core/ai_provider.h"

namespace aim::platform {

/// Ответ поставщика или почему его нет.
struct HttpResponse {
    int status = 0;  ///< HTTP-статус; 0 — ответа нет, причина — error
    std::string body;
    std::string error;  ///< игроку, на его языке
};

/// Ответ — не больше: ответ модели много короче, лишнее — не наше.
inline constexpr std::size_t kMaxResponseBytes = std::size_t{8} * 1024 * 1024;
/// Ждать соединения и всего ответа — не дольше, с: думающая модель
/// отвечает минутами.
inline constexpr int kConnectTimeoutS = 20;
inline constexpr int kRequestTimeoutS = 300;

/// Сеть есть: на Linux — нашлась libcurl; нет — why, игроку.
bool http_available(std::string& why);

/// Один запрос в своём потоке: начинается сразу, ответ — когда done().
class HttpCall {
public:
    /// Запрос request с ключом key: пустой — без заголовка ключа.
    HttpCall(core::HttpRequest request, std::string key);
    /// Ответа не дождались — запрос прерывается: libcurl — сразу, WinHTTP
    /// — поток доделает его сам, ответ никто не прочтёт (§10).
    ~HttpCall();
    HttpCall(const HttpCall&) = delete;
    HttpCall& operator=(const HttpCall&) = delete;
    HttpCall(HttpCall&&) = delete;
    HttpCall& operator=(HttpCall&&) = delete;

    [[nodiscard]] bool done() const;
    /// Ответ, когда done(); до того — пусто.
    [[nodiscard]] HttpResponse result() const;

    /// Общее у окна и потока запроса.
    struct Shared {
        std::atomic<bool> cancel{false};
        std::atomic<bool> done{false};
        HttpResponse response;  ///< пишет поток до done, читает окно после
    };

private:
    std::shared_ptr<Shared> shared_;
    std::thread thread_;
};

namespace detail {
/// Запрос целиком, в потоке запроса; cancel — прервать, когда можно.
HttpResponse perform(const core::HttpRequest& request, const std::string& key,
                     const std::atomic<bool>& cancel);
/// Поток прерывается быстро — его можно ждать в ~HttpCall.
bool cancel_is_quick();
}  // namespace detail

}  // namespace aim::platform
