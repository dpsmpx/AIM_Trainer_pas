#pragma once

// Ключи API игрока (D-98) — в системном хранилище: Windows — диспетчер
// учётных данных (CredWriteW), Linux — Secret Service через системную
// libsecret, подгружаемую при работе (dlopen). Хранилища нет или оно не
// приняло ключ — ключ в памяти до закрытия программы, игроку — почему. В
// файлах программы и папке сохранений ключа нет.

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace aim::platform {

class KeyStore {
public:
    /// use_system — системное хранилище; false — только память (проверки).
    explicit KeyStore(bool use_system = true) : use_system_(use_system) {}

    /// Ключи переживут закрытие программы; нет — why, игроку.
    bool persistent(std::string& why);
    /// Ключ поставщика provider (слово core::provider_word); нет — пусто.
    std::optional<std::string> load(std::string_view provider);
    /// Сохранить ключ; пустой — забыть. Не годится (core::api_key_valid) —
    /// false. Хранилище не приняло — ключ в памяти до закрытия, false и
    /// error — почему.
    bool save(std::string_view provider, const std::string& key, std::string& error);

private:
    bool use_system_;
    std::optional<bool> available_;
    std::string why_;
    std::map<std::string, std::string, std::less<>> memory_;
};

namespace detail {
/// Системное хранилище есть; нет — why.
bool store_available(std::string& why);
/// Ключ из хранилища; нет — пусто.
std::optional<std::string> store_load(std::string_view provider);
bool store_save(std::string_view provider, std::string_view key, std::string& error);
bool store_clear(std::string_view provider, std::string& error);
}  // namespace detail

}  // namespace aim::platform
