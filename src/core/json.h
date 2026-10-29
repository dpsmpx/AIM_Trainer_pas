#pragma once

// JSON (D-98): запросы к нейросети и её ответы, описания операций
// конструктора, код сценария (D-111). Свой разбор и запись, без окна и
// чужого кода: ответ
// поставщика — недоверенный текст, разбор не верит ему (глубина, UTF-8 как
// есть, числа — только конечные). Разбор, запись, сравнение и копия — без
// рекурсии: обход — своим стеком.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aim::core {

struct JsonMember;

/// Значение JSON: null, логическое, число, строка, массив или объект;
/// порядок членов объекта — как записан. Только перемещается; копия —
/// clone().
class Json {
public:
    enum class Kind : std::uint8_t { Null, Bool, Number, String, Array, Object };

    Json() = default;
    Json(const Json&) = delete;
    Json& operator=(const Json&) = delete;
    Json(Json&&) = default;
    Json& operator=(Json&&) = default;
    ~Json() = default;

    static Json boolean(bool value);
    static Json number(double value);
    static Json string(std::string value);
    static Json array();
    static Json object();

    [[nodiscard]] Kind kind() const { return kind_; }
    [[nodiscard]] bool is_null() const { return kind_ == Kind::Null; }
    [[nodiscard]] std::optional<bool> as_bool() const;
    [[nodiscard]] std::optional<double> as_number() const;
    /// Целое — число без дробной части в границах int; иначе пусто.
    [[nodiscard]] std::optional<int> as_int() const;
    /// Строка; не строка — пусто.
    [[nodiscard]] const std::string* as_string() const;
    /// Элементы массива; не массив — пусто.
    [[nodiscard]] const std::vector<Json>& items() const { return items_; }
    /// Члены объекта по порядку; не объект — пусто.
    [[nodiscard]] const std::vector<JsonMember>& members() const { return members_; }
    /// Член объекта key; нет или не объект — nullptr.
    [[nodiscard]] const Json* find(std::string_view key) const;
    /// Строка члена key; нет или не строка — пусто.
    [[nodiscard]] std::optional<std::string> string_at(std::string_view key) const;

    /// В конец массива (null становится массивом).
    Json& push(Json value);
    /// Член key объекта (null становится объектом): есть — заменить.
    /// key_offset — где имя в тексте разбора.
    Json& set(std::string key, Json value, std::size_t key_offset = 0);
    /// Где значение начинается в тексте разбора (байт); собранное в
    /// программе — 0. Сравнение его не видит.
    [[nodiscard]] std::size_t offset() const { return offset_; }
    void set_offset(std::size_t at) { offset_ = at; }
    /// Копия со всеми вложенными значениями.
    [[nodiscard]] Json clone() const;

    friend bool operator==(const Json& a, const Json& b);

private:
    Kind kind_ = Kind::Null;
    std::size_t offset_ = 0;
    bool bool_ = false;
    double number_ = 0.0;
    std::string string_;
    std::vector<Json> items_;
    std::vector<JsonMember> members_;
};

struct JsonMember {
    std::string key;
    Json value;
    std::size_t offset = 0;  ///< где имя в тексте разбора (байт)
};

/// Вложенность массивов и объектов — не глубже: ответ поставщика не
/// исчерпает стек.
inline constexpr int kMaxJsonDepth = 64;

/// Ошибка разбора: байт, где разбор встал, и что не так — строкой
/// интерфейса (перевод — tr).
struct JsonError {
    std::size_t at = 0;
    std::string problem;
};

/// Разбор текста; пробелы по краям допускаются. Ошибка — пусто, error —
/// что и где (номер байта).
std::optional<Json> parse_json(std::string_view text, std::string* error = nullptr);
/// То же, ошибка — местом и строкой (код сценария, D-111).
std::optional<Json> parse_json(std::string_view text, JsonError& error);
/// Запись без лишних пробелов: числа — кратчайшей записью (целые — без
/// точки), строки — UTF-8 как есть, кавычки, «\\» и управляющие знаки —
/// экранированы.
std::string write_json(const Json& value);

}  // namespace aim::core
