#include "platform/key_store.h"

#include "core/ai_provider.h"
#include "core/lang.h"

namespace aim::platform {

bool KeyStore::persistent(std::string& why) {
    if (!use_system_) {
        why = core::tr("Ключи — только до закрытия программы");
        return false;
    }
    if (!available_) available_ = detail::store_available(why_);
    why = why_;
    return *available_;
}

std::optional<std::string> KeyStore::load(std::string_view provider) {
    if (const auto it = memory_.find(provider); it != memory_.end()) return it->second;
    std::string why;
    if (!persistent(why)) return std::nullopt;
    std::optional<std::string> key = detail::store_load(provider);
    if (key) memory_.emplace(std::string(provider), *key);
    return key;
}

bool KeyStore::save(std::string_view provider, const std::string& key, std::string& error) {
    if (!key.empty() && !core::api_key_valid(key)) {
        error = core::tr("Ключ API не годится");
        return false;
    }
    std::string why;
    const bool system = persistent(why);
    if (key.empty()) {
        memory_.erase(std::string(provider));
        return !system || detail::store_clear(provider, error);
    }
    memory_.insert_or_assign(std::string(provider), key);
    if (!system) {
        error = why;
        return false;
    }
    return detail::store_save(provider, key, error);
}

}  // namespace aim::platform
