// HTTP к поставщику нейросети (D-98): запрос в своём потоке к серверу на
// этом компьютере — без внешней сети и без настоящего ключа.

#include "platform/http.h"

#include <gtest/gtest.h>

#include <atomic>
#include <cctype>
#include <chrono>
#include <string>
#include <thread>

#ifndef _WIN32
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace aim::platform {
namespace {

using namespace std::chrono_literals;

// Ждать ответа — не дольше.
bool wait(const HttpCall& call, std::chrono::milliseconds limit = 10'000ms) {
    const auto until = std::chrono::steady_clock::now() + limit;
    while (!call.done() && std::chrono::steady_clock::now() < until)
        std::this_thread::sleep_for(5ms);
    return call.done();
}

core::HttpRequest request_to(std::string url) {
    core::HttpRequest r;
    r.url = std::move(url);
    r.headers = {{"content-type", "application/json"}};
    r.body = R"({"model":"m","messages":[]})";
    r.key_header = "Authorization";
    r.key_prefix = "Bearer ";
    return r;
}

TEST(Http, RejectsBadUrlAndKeyBeforeNetwork) {
    const HttpCall far(request_to("http://example.com/v1/chat/completions"), "");
    ASSERT_TRUE(wait(far));
    EXPECT_EQ(far.result().status, 0);
    EXPECT_EQ(far.result().error, "Адрес не годится: нужен https://");
    const HttpCall injected(request_to("http://localhost:9/v1"), "abc\r\nX-Evil: 1");
    ASSERT_TRUE(wait(injected));
    EXPECT_EQ(injected.result().error, "Ключ API не годится");
}

TEST(Http, ResultEmptyUntilDone) {
    const HttpResponse none;
    EXPECT_EQ(none.status, 0);
    EXPECT_TRUE(none.body.empty());
    EXPECT_TRUE(none.error.empty());
}

#ifndef _WIN32

// Сервер на один запрос: принимает соединение, читает запрос целиком и
// отвечает reply (пусто — молчит, пока его не закроют).
class OneShotServer {
public:
    explicit OneShotServer(std::string reply) : reply_(std::move(reply)) {
        fd_ = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        if (bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(fd_, 1) != 0)
            ADD_FAILURE() << "сервер проверки не открылся";
        socklen_t len = sizeof(addr);
        getsockname(fd_, reinterpret_cast<sockaddr*>(&addr), &len);
        port_ = ntohs(addr.sin_port);
        thread_ = std::thread([this] { serve(); });
    }
    ~OneShotServer() {
        stop_ = true;
        shutdown(fd_, SHUT_RDWR);
        close(fd_);
        if (const int c = client_.load(); c >= 0) shutdown(c, SHUT_RDWR);
        if (thread_.joinable()) thread_.join();
        if (const int c = client_.load(); c >= 0) close(c);
    }
    OneShotServer(const OneShotServer&) = delete;
    OneShotServer& operator=(const OneShotServer&) = delete;
    OneShotServer(OneShotServer&&) = delete;
    OneShotServer& operator=(OneShotServer&&) = delete;

    [[nodiscard]] std::string url(std::string_view path) const {
        return "http://127.0.0.1:" + std::to_string(port_) + std::string(path);
    }
    /// Принятый запрос: сервер ответил и закончил.
    [[nodiscard]] const std::string& received() {
        if (thread_.joinable()) thread_.join();
        return received_;
    }

private:
    void serve() {
        const int client = accept(fd_, nullptr, nullptr);
        client_ = client;
        if (client < 0) return;
        std::string data;
        char buf[4096];
        while (!stop_) {
            const std::size_t head = data.find("\r\n\r\n");
            if (head != std::string::npos) {
                std::string low = data.substr(0, head);
                for (char& c : low)
                    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                const std::size_t at = low.find("content-length: ");
                const std::size_t length =
                    at == std::string::npos ? 0 : std::stoul(low.substr(at + 16));
                if (data.size() >= head + 4 + length) break;
            }
            const ssize_t n = recv(client, buf, sizeof(buf), 0);
            if (n <= 0) return;
            data.append(buf, static_cast<std::size_t>(n));
        }
        received_ = data;
        if (reply_.empty()) {
            // Молчать, пока клиент не уйдёт или сервер не закроют.
            while (!stop_ && recv(client, buf, sizeof(buf), 0) > 0) {
            }
            return;
        }
        std::size_t sent = 0;
        while (sent < reply_.size()) {
            const ssize_t n =
                send(client, reply_.data() + sent, reply_.size() - sent, MSG_NOSIGNAL);
            if (n <= 0) break;
            sent += static_cast<std::size_t>(n);
        }
    }

    std::string reply_;
    int fd_ = -1;
    std::atomic<int> client_{-1};
    int port_ = 0;
    std::atomic<bool> stop_{false};
    std::string received_;
    std::thread thread_;
};

std::string reply(int status, std::string_view body) {
    return "HTTP/1.1 " + std::to_string(status) + " X\r\nContent-Type: application/json\r\n" +
           "Content-Length: " + std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" +
           std::string(body);
}

// Сеть на Linux — системная libcurl (dlopen): нет её — проверять нечего.
bool have_network() {
    std::string why;
    return http_available(why);
}

TEST(Http, PostsBodyHeadersAndKey) {
    if (!have_network()) GTEST_SKIP() << "нет libcurl";
    OneShotServer server(reply(200, R"({"ok":true})"));
    const HttpCall call(request_to(server.url("/v1/chat/completions")), "not-a-real-key");
    ASSERT_TRUE(wait(call));
    const HttpResponse r = call.result();
    EXPECT_EQ(r.status, 200) << r.error;
    EXPECT_EQ(r.body, R"({"ok":true})");
    const std::string& got = server.received();
    EXPECT_TRUE(got.starts_with("POST /v1/chat/completions HTTP/1.1\r\n")) << got;
    EXPECT_NE(got.find("\r\ncontent-type: application/json\r\n"), std::string::npos) << got;
    EXPECT_NE(got.find("\r\nAuthorization: Bearer not-a-real-key\r\n"), std::string::npos) << got;
    EXPECT_TRUE(got.ends_with("\r\n\r\n" + request_to("").body)) << got;
}

TEST(Http, NoKeyNoHeader) {
    if (!have_network()) GTEST_SKIP() << "нет libcurl";
    OneShotServer server(reply(200, "{}"));
    const HttpCall call(request_to(server.url("/v1")), "");
    ASSERT_TRUE(wait(call));
    EXPECT_EQ(call.result().status, 200);
    EXPECT_EQ(server.received().find("Authorization"), std::string::npos);
}

TEST(Http, ErrorStatusKeepsBody) {
    if (!have_network()) GTEST_SKIP() << "нет libcurl";
    const OneShotServer server(reply(401, R"({"error":{"message":"bad key"}})"));
    const HttpCall call(request_to(server.url("/v1")), "not-a-real-key");
    ASSERT_TRUE(wait(call));
    EXPECT_EQ(call.result().status, 401);
    EXPECT_EQ(call.result().body, R"({"error":{"message":"bad key"}})");
    EXPECT_TRUE(call.result().error.empty());
}

TEST(Http, TooBigReply) {
    if (!have_network()) GTEST_SKIP() << "нет libcurl";
    const OneShotServer server(reply(200, std::string(kMaxResponseBytes + 1, 'x')));
    const HttpCall call(request_to(server.url("/v1")), "");
    ASSERT_TRUE(wait(call));
    EXPECT_EQ(call.result().status, 0);
    EXPECT_EQ(call.result().error, "Ответ поставщика слишком большой");
}

TEST(Http, Refused) {
    if (!have_network()) GTEST_SKIP() << "нет libcurl";
    std::string url;
    {
        // Порт был свободен и снова свободен: соединения нет.
        const OneShotServer probe(reply(200, "{}"));
        url = probe.url("/v1");
    }
    const HttpCall call(request_to(url), "");
    ASSERT_TRUE(wait(call));
    EXPECT_EQ(call.result().status, 0);
    EXPECT_TRUE(call.result().error.starts_with("Сеть: ")) << call.result().error;
}

TEST(Http, CancelIsQuick) {
    if (!have_network()) GTEST_SKIP() << "нет libcurl";
    const OneShotServer server("");
    const auto start = std::chrono::steady_clock::now();
    {
        const HttpCall call(request_to(server.url("/v1")), "");
        std::this_thread::sleep_for(200ms);
        EXPECT_FALSE(call.done());
    }
    // Прогресс libcurl зовётся не реже раза в секунду.
    EXPECT_LT(std::chrono::steady_clock::now() - start, 3s);
}

#endif

}  // namespace
}  // namespace aim::platform
