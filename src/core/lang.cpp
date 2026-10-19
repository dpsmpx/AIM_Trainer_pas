#include "core/lang.h"

#include <unordered_map>

namespace aim::core {

namespace {

Lang& current() {
    static Lang value = Lang::Ru;
    return value;
}

const std::unordered_map<std::string_view, std::string_view>& english() {
    static const std::unordered_map<std::string_view, std::string_view> map = [] {
        std::unordered_map<std::string_view, std::string_view> m;
        for (const Translation& t : english_table())
            m.emplace(t.ru, t.en);
        return m;
    }();
    return map;
}

}  // namespace

Lang lang() {
    return current();
}

void set_lang(Lang value) {
    current() = value;
}

std::string_view tr(std::string_view ru) {
    if (current() == Lang::Ru) return ru;
    const auto it = english().find(ru);
    return it != english().end() ? it->second : ru;
}

std::string_view lang_word(Lang value) {
    return value == Lang::En ? "en" : "ru";
}

std::optional<Lang> parse_lang(std::string_view word) {
    if (word == "ru") return Lang::Ru;
    if (word == "en") return Lang::En;
    return std::nullopt;
}

std::string_view lang_name(Lang value) {
    return value == Lang::En ? "English" : "Русский";  // не переводится
}

Lang system_lang(std::span<const std::string_view> languages) {
    for (const std::string_view code : languages) {
        if (code.starts_with("ru")) return Lang::Ru;
        if (code.starts_with("en")) return Lang::En;
    }
    return Lang::En;
}

}  // namespace aim::core
