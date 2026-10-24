#include "platform/http.h"

#include <utility>

#include "core/lang.h"

namespace aim::platform {

HttpCall::HttpCall(core::HttpRequest request, std::string key)
    : shared_(std::make_shared<Shared>()) {
    // Библиотека сети — загружена и готова до первого потока запроса.
    std::string why;
    http_available(why);
    // Поток держит свою копию общего: окно может уйти раньше него.
    thread_ = std::thread([shared = shared_, request = std::move(request), key = std::move(key)] {
        // Ключ — в заголовок, адрес — в сеть: проверены и здесь, у самой сети.
        if (!key.empty() && !core::api_key_valid(key))
            shared->response.error = core::tr("Ключ API не годится");
        else if (!core::url_allowed(request.url))
            shared->response.error = core::tr("Адрес не годится: нужен https://");
        else
            shared->response = detail::perform(request, key, shared->cancel);
        shared->done.store(true, std::memory_order_release);
    });
}

HttpCall::~HttpCall() {
    shared_->cancel.store(true);
    if (!thread_.joinable()) return;
    if (shared_->done.load(std::memory_order_acquire) || detail::cancel_is_quick())
        thread_.join();
    else
        thread_.detach();
}

bool HttpCall::done() const {
    return shared_->done.load(std::memory_order_acquire);
}

HttpResponse HttpCall::result() const {
    if (!done()) return {};
    return shared_->response;
}

}  // namespace aim::platform
