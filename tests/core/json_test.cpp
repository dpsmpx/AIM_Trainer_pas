#include "core/json.h"

#include <gtest/gtest.h>

#include <limits>
#include <optional>
#include <string>
#include <utility>

namespace aim::core {
namespace {

Json parsed(std::string_view text) {
    std::string error;
    std::optional<Json> j = parse_json(text, &error);
    if (!j) {
        ADD_FAILURE() << text << ": " << error;
        return Json{};
    }
    return std::move(*j);
}

TEST(Json, Scalars) {
    EXPECT_TRUE(parsed("null").is_null());
    EXPECT_EQ(parsed("true").as_bool(), true);
    EXPECT_EQ(parsed("false").as_bool(), false);
    EXPECT_EQ(parsed("0").as_int(), 0);
    EXPECT_EQ(parsed("-12").as_int(), -12);
    EXPECT_EQ(parsed("2.5").as_number(), 2.5);
    EXPECT_EQ(parsed("1e3").as_int(), 1000);
    EXPECT_EQ(parsed("-0.25E-2").as_number(), -0.0025);
    EXPECT_FALSE(parsed("2.5").as_int().has_value());
    EXPECT_FALSE(parsed("1e12").as_int().has_value());
    EXPECT_FALSE(parsed("\"1\"").as_int().has_value());
    EXPECT_EQ(*parsed(" \t\r\n\"x\" \n").as_string(), "x");
}

TEST(Json, Strings) {
    EXPECT_EQ(*parsed(R"("a\"b\\c\/d\b\f\n\r\t")").as_string(), "a\"b\\c/d\b\f\n\r\t");
    EXPECT_EQ(*parsed(R"("Aéя€")").as_string(), "Aéя€");
    // Суррогатная пара — один знак вне основной плоскости.
    EXPECT_EQ(*parsed(R"("🎯")").as_string(), "\U0001F3AF");
    // Одинокая половина — знак замены, разбор не падает.
    EXPECT_EQ(*parsed(R"("\ud83cx")").as_string(), "�x");
    EXPECT_EQ(*parsed(R"("\udfaf")").as_string(), "�");
    EXPECT_EQ(*parsed(R"("\ud83cA")").as_string(), "�A");
    // UTF-8 — как есть.
    EXPECT_EQ(*parsed("\"Этап 1 🎯\"").as_string(), "Этап 1 🎯");
}

TEST(Json, ArraysAndObjects) {
    const Json j = parsed(R"( { "a" : [1, 2, {"b": null}], "c": {}, "d": [ ] } )");
    ASSERT_EQ(j.kind(), Json::Kind::Object);
    ASSERT_EQ(j.members().size(), 3U);
    EXPECT_EQ(j.members()[0].key, "a");
    EXPECT_EQ(j.members()[2].key, "d");
    const Json* a = j.find("a");
    ASSERT_NE(a, nullptr);
    ASSERT_EQ(a->items().size(), 3U);
    EXPECT_EQ(a->items()[1].as_int(), 2);
    ASSERT_NE(a->items()[2].find("b"), nullptr);
    EXPECT_TRUE(a->items()[2].find("b")->is_null());
    EXPECT_EQ(j.find("c")->kind(), Json::Kind::Object);
    EXPECT_EQ(j.find("d")->kind(), Json::Kind::Array);
    EXPECT_EQ(j.find("нет"), nullptr);
    EXPECT_EQ(a->find("a"), nullptr);
}

TEST(Json, DuplicateKeyKeepsLast) {
    const Json j = parsed(R"({"a": 1, "a": 2})");
    ASSERT_EQ(j.members().size(), 1U);
    EXPECT_EQ(j.find("a")->as_int(), 2);
}

TEST(Json, StringAt) {
    const Json j = parsed(R"({"type": "add_stage", "n": 3})");
    EXPECT_EQ(j.string_at("type"), "add_stage");
    EXPECT_FALSE(j.string_at("n").has_value());
    EXPECT_FALSE(j.string_at("нет").has_value());
}

TEST(Json, Rejects) {
    for (const char* bad :
         {"",         " ",     "nul",      "tru",     "falsy",     "01",          "-",
          "1.",       ".5",    "1e",       "+1",      "1e999",     "-1e999",      "NaN",
          "Infinity", "\"abc", "\"a\nb\"", R"("\x")", R"("\u12")", R"("\u12G4")", "[1,]",
          "[1 2]",    "[",     "]",        "{\"a\"}", "{\"a\":}",  "{a:1}",       "{\"a\":1,}",
          "{\"a\":1", "1 2",   "{} x",     "[1]]"}) {
        std::string error;
        EXPECT_FALSE(parse_json(bad, &error).has_value()) << bad;
        EXPECT_FALSE(error.empty()) << bad;
    }
}

TEST(Json, ErrorNamesByte) {
    std::string error;
    EXPECT_FALSE(parse_json("[1, x]", &error).has_value());
    EXPECT_NE(error.find("байт 4"), std::string::npos) << error;
}

TEST(Json, PlacesOfValuesAndKeys) {
    // Где значение и имя члена в тексте — для ошибки кода сценария (D-111).
    const std::string text = "{\"a\": [1, {\"b\": true}], \"c\": \"x\"}";
    const Json j = parsed(text);
    EXPECT_EQ(j.offset(), 0U);
    ASSERT_EQ(j.members().size(), 2U);
    EXPECT_EQ(j.members()[0].offset, 1U);
    const Json& a = j.members()[0].value;
    EXPECT_EQ(a.offset(), text.find('['));
    EXPECT_EQ(a.items()[0].offset(), text.find('1'));
    const Json& inner = a.items()[1];
    EXPECT_EQ(inner.offset(), text.find("{\"b\""));
    EXPECT_EQ(inner.members()[0].offset, text.find("\"b\""));
    EXPECT_EQ(inner.members()[0].value.offset(), text.find("true"));
    EXPECT_EQ(j.members()[1].offset, text.find("\"c\""));
    EXPECT_EQ(j.find("c")->offset(), text.find("\"x\""));
    // Копия — с местами; сравнение мест не видит.
    EXPECT_EQ(j.clone().members()[1].offset, j.members()[1].offset);
    EXPECT_EQ(parsed("[ 1 ]"), parsed("[1]"));
    // Повтор ключа — последний, с местом последнего.
    const Json twice = parsed("{\"k\": 1, \"k\": 2}");
    ASSERT_EQ(twice.members().size(), 1U);
    EXPECT_EQ(twice.members()[0].offset, 9U);
    EXPECT_EQ(twice.find("k")->as_int(), 2);
}

TEST(Json, ErrorPlaceAndProblem) {
    JsonError e;
    EXPECT_FALSE(parse_json("[1, x]", e).has_value());
    EXPECT_EQ(e.at, 4U);
    EXPECT_EQ(e.problem, "не значение");
    const std::string_view open = "{\"a\": 1";
    EXPECT_FALSE(parse_json(open, e).has_value());
    EXPECT_EQ(e.problem, "объект не закрыт");
    EXPECT_EQ(e.at, open.size()) << "конец текста";
}

TEST(Json, DepthLimit) {
    const std::string ok = std::string(kMaxJsonDepth, '[') + std::string(kMaxJsonDepth, ']');
    EXPECT_TRUE(parse_json(ok).has_value());
    const std::string deep =
        std::string(kMaxJsonDepth + 1, '[') + std::string(kMaxJsonDepth + 1, ']');
    EXPECT_FALSE(parse_json(deep).has_value());
    // Ответ без конца не исчерпает стек.
    EXPECT_FALSE(parse_json(std::string(100'000, '[')).has_value());
    EXPECT_FALSE(parse_json(std::string(100'000, '{')).has_value());
}

TEST(Json, WritesCompact) {
    Json j = Json::object();
    j.set("type", Json::string("set_option"));
    j.set("stage", Json::number(2));
    j.set("ratio", Json::number(0.5));
    j.set("neg", Json::number(-3));
    j.set("ok", Json::boolean(true));
    j.set("none", Json{});
    Json& list = j.set("list", Json::array());
    list.push(Json::string("a"));
    list.push(Json::number(1e20));
    EXPECT_EQ(write_json(j),
              R"({"type":"set_option","stage":2,"ratio":0.5,"neg":-3,"ok":true,"none":null,)"
              R"("list":["a",1e+20]})");
    EXPECT_EQ(write_json(Json::array()), "[]");
    EXPECT_EQ(write_json(Json::object()), "{}");
}

TEST(Json, SetReplacesAndKeepsOrder) {
    Json j;
    j.set("a", Json::number(1));
    j.set("b", Json::number(2));
    j.set("a", Json::number(3));
    EXPECT_EQ(write_json(j), R"({"a":3,"b":2})");
}

TEST(Json, NonFiniteNumberIsZero) {
    EXPECT_EQ(write_json(Json::number(std::numeric_limits<double>::infinity())), "0");
    EXPECT_EQ(write_json(Json::number(std::numeric_limits<double>::quiet_NaN())), "0");
}

TEST(Json, EscapesOnWrite) {
    const std::string s = std::string("a\"b\\c\nd\re\tf") + '\x01' + '\x1f' + "Я";
    EXPECT_EQ(write_json(Json::string(s)), R"("a\"b\\c\nd\re\tf\u0001\u001fЯ")");
    EXPECT_EQ(*parsed(write_json(Json::string(s))).as_string(), s);
}

TEST(Json, RoundTrip) {
    const std::string text =
        R"({"name":"Разминка","stages":[{"variants":[{"stimulus":"screen","size":40}],)"
        R"("pass":{"accuracy":75,"reaction_ms":300.5}}],"flags":[true,false,null],"e":""})";
    const Json j = parsed(text);
    EXPECT_EQ(write_json(j), text);
    EXPECT_EQ(parsed(write_json(j)), j);
}

TEST(Json, Clone) {
    const Json j = parsed(R"({"a":[1,{"b":"в","c":[true,null]}],"d":{}})");
    const Json copy = j.clone();
    EXPECT_EQ(copy, j);
    EXPECT_EQ(write_json(copy), write_json(j));
    Json changed = j.clone();
    changed.set("d", Json::number(1));
    EXPECT_NE(changed, j);
}

TEST(Json, Equality) {
    EXPECT_EQ(parsed("[1,2]"), parsed("[1, 2]"));
    EXPECT_NE(parsed("[1,2]"), parsed("[2,1]"));
    EXPECT_NE(parsed(R"({"a":1,"b":2})"), parsed(R"({"b":2,"a":1})"));
    EXPECT_NE(parsed("1"), parsed("\"1\""));
    EXPECT_NE(parsed("null"), parsed("false"));
}

}  // namespace
}  // namespace aim::core
