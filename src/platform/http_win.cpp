// HTTPS на Windows (D-98): WinHTTP в синхронном режиме, в потоке запроса.
// Синхронный запрос нельзя прервать закрытием описателя из другого потока
// (справка WinHttpCloseHandle, §10): отменённый запрос поток доделывает
// сам, ответ никто не читает.

#include <windows.h>
#include <winhttp.h>

#include <string>
#include <string_view>
#include <vector>

#include "core/lang.h"
#include "platform/http.h"

namespace aim::platform {

namespace {

std::wstring widen(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int n =
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    return out;
}

// Описатель WinHTTP: закрывается сам.
class Handle {
public:
    explicit Handle(HINTERNET h) : h_(h) {}
    ~Handle() {
        if (h_ != nullptr) WinHttpCloseHandle(h_);
    }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&&) = delete;
    Handle& operator=(Handle&&) = delete;
    [[nodiscard]] HINTERNET get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }

private:
    HINTERNET h_;
};

// Прокси — как у системы (Windows 8.1+); раньше — настройка WinHTTP.
HINTERNET open_session() {
    HINTERNET h = WinHttpOpen(L"DP AIM Trainer", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                              WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (h != nullptr) return h;
    return WinHttpOpen(L"DP AIM Trainer", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                       WINHTTP_NO_PROXY_BYPASS, 0);
}

HttpResponse failure(std::string_view error) {
    HttpResponse r;
    r.error = error;
    return r;
}

HttpResponse last_error() {
    return failure(core::trf("Сеть Windows: ошибка {}", GetLastError()));
}

}  // namespace

bool http_available(std::string& why) {
    why.clear();
    return true;
}

namespace detail {

bool cancel_is_quick() {
    return false;
}

HttpResponse perform(const core::HttpRequest& request, const std::string& key,
                     const std::atomic<bool>& cancel) {
    const std::wstring url = widen(request.url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = static_cast<DWORD>(-1);
    parts.dwUrlPathLength = static_cast<DWORD>(-1);
    parts.dwExtraInfoLength = static_cast<DWORD>(-1);
    if (WinHttpCrackUrl(url.c_str(), 0, 0, &parts) == FALSE) return last_error();
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    const bool secure = parts.nScheme == INTERNET_SCHEME_HTTPS;

    Handle session(open_session());
    if (!session) return last_error();
    WinHttpSetTimeouts(session.get(), kConnectTimeoutS * 1000, kConnectTimeoutS * 1000,
                       kRequestTimeoutS * 1000, kRequestTimeoutS * 1000);
    Handle connect(WinHttpConnect(session.get(), host.c_str(), parts.nPort, 0));
    if (!connect) return last_error();
    Handle req(WinHttpOpenRequest(connect.get(), L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                  WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0));
    if (!req) return last_error();
    // Без перенаправлений: запрос с ключом не уйдёт на чужой адрес.
    DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(req.get(), WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof(never));

    std::string headers;
    for (const auto& [name, value] : request.headers)
        headers += name + ": " + value + "\r\n";
    if (!key.empty() && !request.key_header.empty())
        headers += request.key_header + ": " + request.key_prefix + key + "\r\n";
    const std::wstring wide_headers = widen(headers);
    const auto size = static_cast<DWORD>(request.body.size());
    if (cancel.load()) return failure(core::tr("Запрос прерван"));
    if (WinHttpSendRequest(req.get(), wide_headers.c_str(), static_cast<DWORD>(-1L),
                           const_cast<char*>(request.body.data()), size, size, 0) == FALSE ||
        WinHttpReceiveResponse(req.get(), nullptr) == FALSE)
        return last_error();

    HttpResponse out;
    DWORD status = 0;
    DWORD status_size = sizeof(status);
    if (WinHttpQueryHeaders(req.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_size,
                            WINHTTP_NO_HEADER_INDEX) == FALSE)
        return last_error();
    std::vector<char> chunk;
    while (true) {
        if (cancel.load()) return failure(core::tr("Запрос прерван"));
        DWORD available = 0;
        if (WinHttpQueryDataAvailable(req.get(), &available) == FALSE) return last_error();
        if (available == 0) break;
        if (out.body.size() + available > kMaxResponseBytes)
            return failure(core::tr("Ответ поставщика слишком большой"));
        chunk.resize(available);
        DWORD read = 0;
        if (WinHttpReadData(req.get(), chunk.data(), available, &read) == FALSE)
            return last_error();
        out.body.append(chunk.data(), read);
    }
    out.status = static_cast<int>(status);
    return out;
}

}  // namespace detail

}  // namespace aim::platform
