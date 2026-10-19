// Язык интерфейса (D-54): у каждого перевода те же подстановки {}, что у
// русской строки, ключи не повторяются; tr — по языку сейчас; язык
// системы — первый из русского и английского. Полноту таблицы проверяет
// tools/check_lang.py.

#include "core/lang.h"

#include <gtest/gtest.h>

#include <array>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace aim::core {
namespace {

// Язык теста — и обратно русский: язык один на программу.
class LangScope {
public:
    explicit LangScope(Lang value) { set_lang(value); }
    ~LangScope() { set_lang(Lang::Ru); }
    LangScope(const LangScope&) = delete;
    LangScope& operator=(const LangScope&) = delete;
};

std::vector<std::string> placeholders(std::string_view s) {
    static const std::regex kPlaceholder(R"(\{[^}]*\})");
    std::vector<std::string> out;
    const std::string text(s);
    for (auto it = std::sregex_iterator(text.begin(), text.end(), kPlaceholder);
         it != std::sregex_iterator(); ++it)
        out.push_back(it->str());
    return out;
}

TEST(Lang, TableKeepsPlaceholdersAndHasNoRepeats) {
    std::set<std::string_view> keys;
    ASSERT_GT(english_table().size(), 300U);
    for (const Translation& t : english_table()) {
        EXPECT_TRUE(keys.insert(t.ru).second) << "строка дважды: " << t.ru;
        EXPECT_FALSE(t.en.empty()) << t.ru;
        EXPECT_EQ(placeholders(t.en), placeholders(t.ru)) << t.ru << " → " << t.en;
    }
}

TEST(Lang, TrFollowsTheLanguage) {
    EXPECT_EQ(lang(), Lang::Ru) << "по умолчанию — русский";
    EXPECT_EQ(tr("Справка"), "Справка");
    {
        const LangScope en(Lang::En);
        EXPECT_EQ(tr("Справка"), "Help");
        EXPECT_EQ(trf("Профиль {}", 2), "Profile 2");
        EXPECT_EQ(trf("{:.0f} мс", 212.4), "212 ms");
        EXPECT_EQ(tr("строки нет в таблице"), "строки нет в таблице") << "нет перевода — русская";
    }
    EXPECT_EQ(trf("Профиль {}", 2), "Профиль 2");
}

TEST(Lang, SystemLanguageIsFirstOfRussianAndEnglish) {
    using L = std::vector<std::string_view>;
    EXPECT_EQ(system_lang(L{"de", "ru-RU", "en"}), Lang::Ru);
    EXPECT_EQ(system_lang(L{"en-US", "ru"}), Lang::En);
    EXPECT_EQ(system_lang(L{"uk", "de"}), Lang::En) << "ни того ни другого — английский";
    EXPECT_EQ(system_lang(L{}), Lang::En);
}

TEST(Lang, WordsAndNames) {
    for (const Lang l : {Lang::Ru, Lang::En})
        EXPECT_EQ(parse_lang(lang_word(l)), l);
    EXPECT_EQ(parse_lang("fr"), std::nullopt);
    EXPECT_EQ(parse_lang(""), std::nullopt);
    EXPECT_EQ(lang_name(Lang::Ru), "Русский") << "название — на самом языке";
    EXPECT_EQ(lang_name(Lang::En), "English");
}

}  // namespace
}  // namespace aim::core
