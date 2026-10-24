// Ключи на Linux (D-98): Secret Service через системную libsecret,
// подгружаемую при работе (dlopen) — в сборке её нет. Объявления — из
// libsecret 0.21.4 (secret-schema.h, secret-password.h) и GLib (gerror.h),
// §10: только то, что берём.

#include <dlfcn.h>

#include <array>
#include <string>

#include "core/lang.h"
#include "platform/key_store.h"

namespace aim::platform {

namespace {

// secret-schema.h: SecretSchemaAttribute и SecretSchema — раскладка как в
// заголовке; gint и enum — int, gpointer — void*.
struct SchemaAttribute {
    const char* name;
    int type;  // SECRET_SCHEMA_ATTRIBUTE_STRING = 0
};
struct Schema {
    const char* name;
    int flags;  // SECRET_SCHEMA_NONE = 0
    std::array<SchemaAttribute, 32> attributes;
    int reserved;
    std::array<void*, 7> reserved_pointers;
};
// gerror.h: GError.
struct GErrorView {
    unsigned domain;
    int code;
    char* message;
};

constexpr Schema kSchema{.name = "io.github.dpsmpx.AimTrainer.ApiKey",
                         .flags = 0,
                         .attributes = {{{.name = "provider", .type = 0}}},
                         .reserved = 0,
                         .reserved_pointers = {}};
constexpr const char* kAttribute = "provider";

struct Secret {
    // Последний аргумент — пары «имя, значение» атрибутов и nullptr.
    int (*store)(const Schema*, const char*, const char*, const char*, void*, GErrorView**,
                 ...) = nullptr;
    char* (*lookup)(const Schema*, void*, GErrorView**, ...) = nullptr;
    int (*clear)(const Schema*, void*, GErrorView**, ...) = nullptr;
    void (*free_password)(char*) = nullptr;
    void (*free_error)(GErrorView*) = nullptr;
    std::string_view problem;  ///< не загружена — почему (по-русски, D-54)

    /// Все функции на месте.
    [[nodiscard]] bool ok() const {
        return store != nullptr && lookup != nullptr && clear != nullptr &&
               free_password != nullptr && free_error != nullptr;
    }
};

template <class F>
bool symbol(void* lib, const char* name, F& out) {
    out = reinterpret_cast<F>(dlsym(lib, name));
    return out != nullptr;
}

Secret load_secret() {
    Secret s;
    void* lib = dlopen("libsecret-1.so.0", RTLD_NOW | RTLD_LOCAL);
    if (lib == nullptr) {
        // Текст — на языке, каким его покажут: переводится при выдаче.
        s.problem = "Нет системной libsecret — ключ хранится до закрытия программы";
        return s;
    }
    // g_error_free — из GLib, от которой зависит libsecret: dlsym по её
    // описателю ищет и в зависимостях.
    const bool ok = symbol(lib, "secret_password_store_sync", s.store) &&
                    symbol(lib, "secret_password_lookup_sync", s.lookup) &&
                    symbol(lib, "secret_password_clear_sync", s.clear) &&
                    symbol(lib, "secret_password_free", s.free_password) &&
                    symbol(lib, "g_error_free", s.free_error);
    if (!ok) {
        s = Secret{};
        s.problem =
            core::tr("Системная libsecret не подошла — ключ хранится до закрытия программы");
    }
    return s;
}

const Secret& secret() {
    static const Secret s = load_secret();
    return s;
}

// Текст ошибки GLib и её освобождение.
std::string take_error(GErrorView* e) {
    if (e == nullptr) return {};
    std::string text = e->message != nullptr ? e->message : "";
    if (secret().free_error != nullptr) secret().free_error(e);
    return text;
}

}  // namespace

namespace detail {

bool store_available(std::string& why) {
    const Secret& s = secret();
    if (!s.ok()) {
        why = core::tr(s.problem);
        return false;
    }
    // Служба есть, только если отвечает: поиск несуществующего ключа без
    // ошибки — служба работает.
    GErrorView* error = nullptr;
    char* found = s.lookup(&kSchema, nullptr, &error, kAttribute, "-", nullptr);
    if (found != nullptr) s.free_password(found);
    const std::string problem = take_error(error);
    if (problem.empty()) return true;
    why =
        core::trf("Хранилище ключей недоступно: {} — ключ хранится до закрытия программы", problem);
    return false;
}

std::optional<std::string> store_load(std::string_view provider) {
    const Secret& s = secret();
    if (!s.ok()) return std::nullopt;
    const std::string name(provider);
    GErrorView* error = nullptr;
    char* found = s.lookup(&kSchema, nullptr, &error, kAttribute, name.c_str(), nullptr);
    take_error(error);
    if (found == nullptr) return std::nullopt;
    std::string key = found;
    s.free_password(found);
    return key;
}

bool store_save(std::string_view provider, std::string_view key, std::string& error) {
    const Secret& s = secret();
    if (!s.ok()) {
        error = core::tr(s.problem);
        return false;
    }
    const std::string name(provider);
    const std::string label = "DP AIM Trainer: " + name;
    const std::string value(key);
    GErrorView* e = nullptr;
    // Коллекция nullptr — по умолчанию (SECRET_COLLECTION_DEFAULT).
    const int ok = s.store(&kSchema, nullptr, label.c_str(), value.c_str(), nullptr, &e, kAttribute,
                           name.c_str(), nullptr);
    const std::string problem = take_error(e);
    if (ok != 0) return true;
    error = core::trf("Хранилище не приняло ключ: {}", problem);
    return false;
}

bool store_clear(std::string_view provider, std::string& error) {
    const Secret& s = secret();
    if (!s.ok()) return true;
    const std::string name(provider);
    GErrorView* e = nullptr;
    s.clear(&kSchema, nullptr, &e, kAttribute, name.c_str(), nullptr);
    // Не найден — не ошибка: ключа и так нет.
    const std::string problem = take_error(e);
    if (problem.empty()) return true;
    error = core::trf("Хранилище не удалило ключ: {}", problem);
    return false;
}

}  // namespace detail

}  // namespace aim::platform
