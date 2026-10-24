// Ключи API игрока (D-98): системное хранилище, а без него — память до
// закрытия программы. Ключи в проверках — не настоящие.

#include "platform/key_store.h"

#include <gtest/gtest.h>

#include <string>

#include "core/ai_provider.h"

namespace aim::platform {
namespace {

TEST(KeyStore, MemoryOnly) {
    KeyStore store(false);
    std::string why;
    EXPECT_FALSE(store.persistent(why));
    EXPECT_EQ(why, "Ключи — только до закрытия программы");
    EXPECT_FALSE(store.load("anthropic").has_value());
    std::string error;
    // Сохранён в памяти, но не в хранилище — false и почему.
    EXPECT_FALSE(store.save("anthropic", "not-a-real-key", error));
    EXPECT_EQ(error, why);
    EXPECT_EQ(store.load("anthropic"), "not-a-real-key");
    EXPECT_FALSE(store.load("openai").has_value());
    error.clear();
    EXPECT_TRUE(store.save("anthropic", "", error));
    EXPECT_FALSE(store.load("anthropic").has_value());
}

TEST(KeyStore, RejectsBadKey) {
    KeyStore store(false);
    std::string error;
    EXPECT_FALSE(store.save("openai", "two words", error));
    EXPECT_EQ(error, "Ключ API не годится");
    EXPECT_FALSE(store.load("openai").has_value());
    EXPECT_FALSE(store.save("openai", std::string(core::kMaxApiKeyBytes + 1, 'k'), error));
    EXPECT_FALSE(store.load("openai").has_value());
}

TEST(KeyStore, SystemOrMemory) {
    // Хранилища нет (здесь — без libsecret или без службы) — как память, с
    // причиной; есть — ключ переживает новый KeyStore и удаляется.
    KeyStore store;
    std::string why;
    const bool persistent = store.persistent(why);
    EXPECT_EQ(why.empty(), persistent) << why;
    std::string error;
    const std::string provider = "aim-trainer-test";
    EXPECT_EQ(store.save(provider, "not-a-real-key", error), persistent) << error;
    EXPECT_EQ(store.load(provider), "not-a-real-key");
    KeyStore again;
    EXPECT_EQ(again.load(provider).has_value(), persistent);
    EXPECT_TRUE(again.save(provider, "", error)) << error;
    KeyStore cleared;
    EXPECT_FALSE(cleared.load(provider).has_value());
}

}  // namespace
}  // namespace aim::platform
