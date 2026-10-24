// HTTPS на Linux (D-98): системная libcurl, подгружается при первом
// запросе (dlopen) — в сборке её нет. Имена и номера — из curl/curl.h
// версии 8.5.0 (§10): объявляем только то, что берём.

#include <dlfcn.h>

#include <array>
#include <cstdint>
#include <format>
#include <string>

#include "core/lang.h"
#include "platform/http.h"

namespace aim::platform {

namespace {

// curl/curl.h: CURLOPT(имя, тип, номер) — номер + CURLOPTTYPE_*:
// LONG 0, OBJECTPOINT 10000, FUNCTIONPOINT 20000, OFF_T 30000.
constexpr int kOptWriteData = 10001;
constexpr int kOptUrl = 10002;
constexpr int kOptErrorBuffer = 10010;
constexpr int kOptWriteFunction = 20011;
constexpr int kOptTimeout = 13;
constexpr int kOptPostFields = 10015;
constexpr int kOptHttpHeader = 10023;
constexpr int kOptNoProgress = 43;
constexpr int kOptPost = 47;
constexpr int kOptXferInfoData = 10057;
constexpr int kOptConnectTimeout = 78;
constexpr int kOptNoSignal = 99;
constexpr int kOptPostFieldSizeLarge = 30120;
constexpr int kOptXferInfoFunction = 20219;
constexpr int kOptProtocols = 181;  // до 7.85.0; битами CURLPROTO_HTTP | CURLPROTO_HTTPS
constexpr int kOptProtocolsStr = 10318;
constexpr long kProtoHttpHttps = 1L | 2L;
// CURLINFO_LONG + 2.
constexpr int kInfoResponseCode = 0x200000 + 2;
constexpr long kGlobalDefault = 3;  // CURL_GLOBAL_SSL | CURL_GLOBAL_WIN32
constexpr int kErrorSize = 256;     // CURL_ERROR_SIZE
constexpr int kOk = 0;              // CURLE_OK
constexpr int kAbortedByCallback = 42;
constexpr int kWriteError = 23;

struct CurlSlist;

// Функции libcurl по указателям из dlsym.
struct Curl {
    void* (*easy_init)() = nullptr;
    int (*easy_setopt)(void*, int, ...) = nullptr;
    int (*easy_perform)(void*) = nullptr;
    int (*easy_getinfo)(void*, int, ...) = nullptr;
    void (*easy_cleanup)(void*) = nullptr;
    CurlSlist* (*slist_append)(CurlSlist*, const char*) = nullptr;
    void (*slist_free_all)(CurlSlist*) = nullptr;
    const char* (*easy_strerror)(int) = nullptr;
    int (*global_init)(long) = nullptr;
    std::string_view problem;  ///< не загружена — почему (по-русски, D-54)

    /// Все функции на месте.
    [[nodiscard]] bool ok() const {
        return easy_init != nullptr && easy_setopt != nullptr && easy_perform != nullptr &&
               easy_getinfo != nullptr && easy_cleanup != nullptr && slist_append != nullptr &&
               slist_free_all != nullptr && easy_strerror != nullptr && global_init != nullptr;
    }
};

template <class F>
bool symbol(void* lib, const char* name, F& out) {
    out = reinterpret_cast<F>(dlsym(lib, name));
    return out != nullptr;
}

Curl load_curl() {
    Curl c;
    void* lib = nullptr;
    // Сборка с OpenSSL, затем с GnuTLS (Debian, Ubuntu).
    for (const char* name : {"libcurl.so.4", "libcurl-gnutls.so.4"}) {
        lib = dlopen(name, RTLD_NOW | RTLD_LOCAL);
        if (lib != nullptr) break;
    }
    if (lib == nullptr) {
        // Текст — на языке, каким его покажут: переводится при выдаче.
        c.problem = "Нет системной libcurl — запросы к нейросети недоступны";
        return c;
    }
    const bool ok = symbol(lib, "curl_easy_init", c.easy_init) &&
                    symbol(lib, "curl_easy_setopt", c.easy_setopt) &&
                    symbol(lib, "curl_easy_perform", c.easy_perform) &&
                    symbol(lib, "curl_easy_getinfo", c.easy_getinfo) &&
                    symbol(lib, "curl_easy_cleanup", c.easy_cleanup) &&
                    symbol(lib, "curl_slist_append", c.slist_append) &&
                    symbol(lib, "curl_slist_free_all", c.slist_free_all) &&
                    symbol(lib, "curl_easy_strerror", c.easy_strerror) &&
                    symbol(lib, "curl_global_init", c.global_init);
    if (!ok || c.global_init(kGlobalDefault) != kOk) {
        c = Curl{};
        c.problem = "Системная libcurl не подошла — запросы к нейросети недоступны";
    }
    // Библиотека остаётся загруженной до выхода: её функции зовут потоки.
    return c;
}

// Загружается один раз — при первом обращении из окна (http_available или
// HttpCall): curl_global_init — до потоков запросов.
const Curl& curl() {
    static const Curl c = load_curl();
    return c;
}

struct Transfer {
    std::string body;
    bool too_big = false;
    const std::atomic<bool>* cancel = nullptr;
};

std::size_t on_write(char* data, std::size_t size, std::size_t count, void* user) {
    auto* t = static_cast<Transfer*>(user);
    const std::size_t bytes = size * count;
    if (t->body.size() + bytes > kMaxResponseBytes) {
        t->too_big = true;
        return 0;  // меньше, чем дали, — CURLE_WRITE_ERROR
    }
    t->body.append(data, bytes);
    return bytes;
}

// Зовётся при передаче и не реже раза в секунду: не ноль — прервать.
int on_progress(void* user, std::int64_t /*dltotal*/, std::int64_t /*dlnow*/,
                std::int64_t /*ultotal*/, std::int64_t /*ulnow*/) {
    const auto* t = static_cast<const Transfer*>(user);
    return t->cancel->load() ? 1 : 0;
}

}  // namespace

bool http_available(std::string& why) {
    why = core::tr(curl().problem);
    return why.empty();
}

namespace detail {

bool cancel_is_quick() {
    return true;
}

HttpResponse perform(const core::HttpRequest& request, const std::string& key,
                     const std::atomic<bool>& cancel) {
    HttpResponse out;
    const Curl& c = curl();
    if (!c.ok()) {
        out.error = core::tr(c.problem);
        return out;
    }
    void* h = c.easy_init();
    if (h == nullptr) {
        out.error = core::tr("Не удалось начать запрос");
        return out;
    }
    CurlSlist* headers = nullptr;
    for (const auto& [name, value] : request.headers)
        headers = c.slist_append(headers, std::format("{}: {}", name, value).c_str());
    if (!key.empty() && !request.key_header.empty())
        headers = c.slist_append(
            headers, std::format("{}: {}{}", request.key_header, request.key_prefix, key).c_str());
    Transfer t{.body = {}, .too_big = false, .cancel = &cancel};
    std::array<char, kErrorSize> error{};
    c.easy_setopt(h, kOptUrl, request.url.c_str());
    // Только http и https; перенаправления — нет (по умолчанию): запрос с
    // ключом не уйдёт на чужой адрес.
    if (c.easy_setopt(h, kOptProtocolsStr, "http,https") != kOk)
        c.easy_setopt(h, kOptProtocols, kProtoHttpHttps);
    c.easy_setopt(h, kOptPost, 1L);
    c.easy_setopt(h, kOptPostFields, request.body.data());
    c.easy_setopt(h, kOptPostFieldSizeLarge, static_cast<std::int64_t>(request.body.size()));
    c.easy_setopt(h, kOptHttpHeader, headers);
    c.easy_setopt(h, kOptWriteFunction, &on_write);
    c.easy_setopt(h, kOptWriteData, &t);
    c.easy_setopt(h, kOptNoProgress, 0L);
    c.easy_setopt(h, kOptXferInfoFunction, &on_progress);
    c.easy_setopt(h, kOptXferInfoData, &t);
    c.easy_setopt(h, kOptErrorBuffer, error.data());
    c.easy_setopt(h, kOptConnectTimeout, static_cast<long>(kConnectTimeoutS));
    c.easy_setopt(h, kOptTimeout, static_cast<long>(kRequestTimeoutS));
    // Без сигналов: запрос — не в главном потоке.
    c.easy_setopt(h, kOptNoSignal, 1L);
    const int code = c.easy_perform(h);
    long status = 0;
    c.easy_getinfo(h, kInfoResponseCode, &status);
    c.easy_cleanup(h);
    c.slist_free_all(headers);
    if (code == kOk) {
        out.status = static_cast<int>(status);
        out.body = std::move(t.body);
        return out;
    }
    if (code == kWriteError && t.too_big)
        out.error = core::tr("Ответ поставщика слишком большой");
    else if (code == kAbortedByCallback)
        out.error = core::tr("Запрос прерван");
    else
        out.error = core::trf("Сеть: {}", error[0] != '\0' ? error.data() : c.easy_strerror(code));
    return out;
}

}  // namespace detail

}  // namespace aim::platform
