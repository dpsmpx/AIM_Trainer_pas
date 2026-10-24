// Ключи на Windows (D-98): диспетчер учётных данных — общие учётные данные
// «DP AIM Trainer/<поставщик>», ключ — байтами UTF-8, на этого
// пользователя этого компьютера (CRED_PERSIST_LOCAL_MACHINE).

// wincred.h — только после windows.h: ему нужны его типы.
// clang-format off
#include <windows.h>
#include <wincred.h>
// clang-format on

#include <string>
#include <vector>

#include "core/lang.h"
#include "platform/key_store.h"

namespace aim::platform {

namespace {

std::wstring target(std::string_view provider) {
    std::wstring out = L"DP AIM Trainer/";
    for (const char c : provider)
        out += static_cast<wchar_t>(static_cast<unsigned char>(c));
    return out;
}

}  // namespace

namespace detail {

bool store_available(std::string& why) {
    why.clear();
    return true;
}

std::optional<std::string> store_load(std::string_view provider) {
    const std::wstring name = target(provider);
    PCREDENTIALW cred = nullptr;
    if (CredReadW(name.c_str(), CRED_TYPE_GENERIC, 0, &cred) == FALSE) return std::nullopt;
    std::string key(reinterpret_cast<const char*>(cred->CredentialBlob), cred->CredentialBlobSize);
    CredFree(cred);
    return key;
}

bool store_save(std::string_view provider, std::string_view key, std::string& error) {
    std::wstring name = target(provider);
    std::vector<BYTE> blob(key.begin(), key.end());
    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = name.data();
    cred.CredentialBlobSize = static_cast<DWORD>(blob.size());
    cred.CredentialBlob = blob.data();
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    if (CredWriteW(&cred, 0) != FALSE) return true;
    error = core::trf("Диспетчер учётных данных не принял ключ: ошибка {}", GetLastError());
    return false;
}

bool store_clear(std::string_view provider, std::string& error) {
    const std::wstring name = target(provider);
    if (CredDeleteW(name.c_str(), CRED_TYPE_GENERIC, 0) != FALSE) return true;
    const DWORD code = GetLastError();
    if (code == ERROR_NOT_FOUND) return true;
    error = core::trf("Диспетчер учётных данных не удалил ключ: ошибка {}", code);
    return false;
}

}  // namespace detail

}  // namespace aim::platform
