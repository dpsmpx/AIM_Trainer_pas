#include "core/json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>
#include <limits>
#include <system_error>
#include <utility>

namespace aim::core {

Json Json::boolean(bool value) {
    Json j;
    j.kind_ = Kind::Bool;
    j.bool_ = value;
    return j;
}

Json Json::number(double value) {
    Json j;
    j.kind_ = Kind::Number;
    j.number_ = std::isfinite(value) ? value : 0.0;
    return j;
}

Json Json::string(std::string value) {
    Json j;
    j.kind_ = Kind::String;
    j.string_ = std::move(value);
    return j;
}

Json Json::array() {
    Json j;
    j.kind_ = Kind::Array;
    return j;
}

Json Json::object() {
    Json j;
    j.kind_ = Kind::Object;
    return j;
}

std::optional<bool> Json::as_bool() const {
    if (kind_ != Kind::Bool) return std::nullopt;
    return bool_;
}

std::optional<double> Json::as_number() const {
    if (kind_ != Kind::Number) return std::nullopt;
    return number_;
}

std::optional<int> Json::as_int() const {
    if (kind_ != Kind::Number || number_ != std::trunc(number_) ||
        number_ < std::numeric_limits<int>::min() || number_ > std::numeric_limits<int>::max())
        return std::nullopt;
    return static_cast<int>(number_);
}

const std::string* Json::as_string() const {
    return kind_ == Kind::String ? &string_ : nullptr;
}

const Json* Json::find(std::string_view key) const {
    for (const JsonMember& m : members_)
        if (m.key == key) return &m.value;
    return nullptr;
}

std::optional<std::string> Json::string_at(std::string_view key) const {
    const Json* v = find(key);
    const std::string* s = v != nullptr ? v->as_string() : nullptr;
    if (s == nullptr) return std::nullopt;
    return *s;
}

Json& Json::push(Json value) {
    if (kind_ == Kind::Null) kind_ = Kind::Array;
    items_.push_back(std::move(value));
    return items_.back();
}

Json& Json::set(std::string key, Json value, std::size_t key_offset) {
    if (kind_ == Kind::Null) kind_ = Kind::Object;
    for (JsonMember& m : members_) {
        if (m.key == key) {
            m.value = std::move(value);
            m.offset = key_offset;
            return m.value;
        }
    }
    members_.push_back({.key = std::move(key), .value = std::move(value), .offset = key_offset});
    return members_.back().value;
}

Json Json::clone() const {
    // Пара «откуда — куда»: вложенные векторы получают размер раньше, чем их
    // элементы уходят в стек, — адреса в стеке не меняются.
    Json out;
    std::vector<std::pair<const Json*, Json*>> todo{{this, &out}};
    while (!todo.empty()) {
        const auto [from, to] = todo.back();
        todo.pop_back();
        to->kind_ = from->kind_;
        to->offset_ = from->offset_;
        to->bool_ = from->bool_;
        to->number_ = from->number_;
        to->string_ = from->string_;
        to->items_.resize(from->items_.size());
        for (std::size_t i = 0; i < from->items_.size(); ++i)
            todo.emplace_back(&from->items_[i], &to->items_[i]);
        to->members_.resize(from->members_.size());
        for (std::size_t i = 0; i < from->members_.size(); ++i) {
            to->members_[i].key = from->members_[i].key;
            to->members_[i].offset = from->members_[i].offset;
            todo.emplace_back(&from->members_[i].value, &to->members_[i].value);
        }
    }
    return out;
}

bool operator==(const Json& a, const Json& b) {
    std::vector<std::pair<const Json*, const Json*>> todo{{&a, &b}};
    while (!todo.empty()) {
        const auto [x, y] = todo.back();
        todo.pop_back();
        if (x->kind_ != y->kind_) return false;
        switch (x->kind_) {
            case Json::Kind::Null: break;
            case Json::Kind::Bool:
                if (x->bool_ != y->bool_) return false;
                break;
            case Json::Kind::Number:
                if (x->number_ != y->number_) return false;
                break;
            case Json::Kind::String:
                if (x->string_ != y->string_) return false;
                break;
            case Json::Kind::Array:
                if (x->items_.size() != y->items_.size()) return false;
                for (std::size_t i = 0; i < x->items_.size(); ++i)
                    todo.emplace_back(&x->items_[i], &y->items_[i]);
                break;
            case Json::Kind::Object:
                if (x->members_.size() != y->members_.size()) return false;
                for (std::size_t i = 0; i < x->members_.size(); ++i) {
                    if (x->members_[i].key != y->members_[i].key) return false;
                    todo.emplace_back(&x->members_[i].value, &y->members_[i].value);
                }
                break;
        }
    }
    return true;
}

namespace {

class Parser {
public:
    explicit Parser(std::string_view text) : text_(text) {}

    std::optional<Json> document(JsonError& error) {
        std::optional<Json> value = parse_document();
        if (!value) error = {.at = std::min(at_, text_.size()), .problem = problem_};
        return value;
    }

private:
    // Что не так — для журнала, ответа модели и окна кода (D-111).
    std::optional<Json> fail(std::string_view what) {
        if (problem_.empty()) problem_ = what;
        return std::nullopt;
    }

    void skip_space() {
        while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' ||
                                      text_[at_] == '\n' || text_[at_] == '\r'))
            ++at_;
    }

    bool take(std::string_view word) {
        if (text_.substr(at_, word.size()) != word) return false;
        at_ += word.size();
        return true;
    }

    // Открытый массив или объект и имя члена, чьё значение читается, и
    // где это имя.
    struct Open {
        Json value;
        std::string key;
        std::size_t key_at = 0;
    };

    std::optional<Json> parse_document() {
        std::vector<Open> open;
        skip_space();
        while (true) {
            // Значение: простое — сразу; массив или объект — в стек, пока не
            // закроется.
            Json value;
            const std::size_t start = at_;
            if (at_ < text_.size() && (text_[at_] == '[' || text_[at_] == '{')) {
                if (open.size() >= static_cast<std::size_t>(kMaxJsonDepth))
                    return fail("слишком глубоко");
                const bool is_array = text_[at_] == '[';
                ++at_;
                skip_space();
                if (at_ < text_.size() && text_[at_] == (is_array ? ']' : '}')) {
                    ++at_;
                    value = is_array ? Json::array() : Json::object();
                    value.set_offset(start);
                } else {
                    open.push_back({.value = is_array ? Json::array() : Json::object(),
                                    .key = {},
                                    .key_at = 0});
                    open.back().value.set_offset(start);
                    if (!is_array && !member_name(open.back().key, open.back().key_at))
                        return std::nullopt;
                    continue;
                }
            } else {
                std::optional<Json> scalar = parse_scalar();
                if (!scalar) return std::nullopt;
                value = std::move(*scalar);
                value.set_offset(start);
            }
            // Готовое значение — в открытый массив или объект; закрытый —
            // готовое значение для следующего снизу.
            while (true) {
                if (open.empty()) {
                    skip_space();
                    if (at_ != text_.size()) return fail("лишнее после значения");
                    return value;
                }
                Open& top = open.back();
                const bool is_array = top.value.kind() == Json::Kind::Array;
                if (is_array)
                    top.value.push(std::move(value));
                else
                    top.value.set(std::move(top.key), std::move(value), top.key_at);
                skip_space();
                if (at_ >= text_.size())
                    return fail(is_array ? "массив не закрыт" : "объект не закрыт");
                if (text_[at_] == ',') {
                    ++at_;
                    skip_space();
                    if (!is_array && !member_name(top.key, top.key_at)) return std::nullopt;
                    break;
                }
                if (text_[at_] != (is_array ? ']' : '}'))
                    return fail(is_array ? "нет запятой в массиве" : "нет запятой в объекте");
                ++at_;
                value = std::move(top.value);
                open.pop_back();
            }
        }
    }

    // Имя члена и двоеточие; за ними — пробелы до значения. key_at — где имя.
    bool member_name(std::string& key, std::size_t& key_at) {
        if (at_ >= text_.size() || text_[at_] != '"') {
            fail("нет имени члена");
            return false;
        }
        key_at = at_;
        std::optional<std::string> name = parse_string();
        if (!name) return false;
        skip_space();
        if (at_ >= text_.size() || text_[at_] != ':') {
            fail("нет двоеточия");
            return false;
        }
        ++at_;
        skip_space();
        key = std::move(*name);
        return true;
    }

    std::optional<Json> parse_scalar() {
        if (at_ >= text_.size()) return fail("неожиданный конец");
        if (take("null")) return Json{};
        if (take("true")) return Json::boolean(true);
        if (take("false")) return Json::boolean(false);
        if (text_[at_] != '"') return parse_number();
        std::optional<std::string> s = parse_string();
        if (!s) return std::nullopt;
        return Json::string(std::move(*s));
    }

    std::optional<Json> parse_number() {
        // Как в JSON: минус, цифры без ведущих нулей, дробная часть, порядок.
        const std::size_t start = at_;
        if (at_ < text_.size() && text_[at_] == '-') ++at_;
        const auto digits = [&] {
            const std::size_t from = at_;
            while (at_ < text_.size() && text_[at_] >= '0' && text_[at_] <= '9')
                ++at_;
            return at_ - from;
        };
        const std::size_t int_start = at_;
        const std::size_t int_digits = digits();
        if (int_digits == 0) return fail("не значение");
        if (int_digits > 1 && text_[int_start] == '0') return fail("ведущий ноль");
        if (at_ < text_.size() && text_[at_] == '.') {
            ++at_;
            if (digits() == 0) return fail("нет цифр после точки");
        }
        if (at_ < text_.size() && (text_[at_] == 'e' || text_[at_] == 'E')) {
            ++at_;
            if (at_ < text_.size() && (text_[at_] == '+' || text_[at_] == '-')) ++at_;
            if (digits() == 0) return fail("нет цифр порядка");
        }
        double value = 0.0;
        const char* first = text_.data() + start;
        const char* last = text_.data() + at_;
        const auto [end, ec] = std::from_chars(first, last, value);
        if (ec != std::errc{} || end != last || !std::isfinite(value))
            return fail("число вне границ");
        return Json::number(value);
    }

    // Четыре шестнадцатеричные цифры \uXXXX.
    std::optional<unsigned> hex4() {
        if (text_.size() - at_ < 4) return std::nullopt;
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[at_++];
            value <<= 4U;
            if (c >= '0' && c <= '9')
                value |= static_cast<unsigned>(c - '0');
            else if (c >= 'a' && c <= 'f')
                value |= static_cast<unsigned>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F')
                value |= static_cast<unsigned>(c - 'A' + 10);
            else
                return std::nullopt;
        }
        return value;
    }

    static void append_utf8(std::string& out, unsigned code) {
        if (code < 0x80U) {
            out += static_cast<char>(code);
        } else if (code < 0x800U) {
            out += static_cast<char>(0xC0U | (code >> 6U));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        } else if (code < 0x10000U) {
            out += static_cast<char>(0xE0U | (code >> 12U));
            out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        } else {
            out += static_cast<char>(0xF0U | (code >> 18U));
            out += static_cast<char>(0x80U | ((code >> 12U) & 0x3FU));
            out += static_cast<char>(0x80U | ((code >> 6U) & 0x3FU));
            out += static_cast<char>(0x80U | (code & 0x3FU));
        }
    }

    std::optional<std::string> parse_string() {
        ++at_;  // "
        std::string out;
        while (at_ < text_.size()) {
            const char c = text_[at_++];
            if (c == '"') return out;
            if (static_cast<unsigned char>(c) < 0x20U) {
                fail("управляющий знак в строке");
                return std::nullopt;
            }
            if (c != '\\') {
                out += c;
                continue;
            }
            if (at_ >= text_.size()) break;
            const char e = text_[at_++];
            switch (e) {
                case '"': out += '"'; break;
                case '\\': out += '\\'; break;
                case '/': out += '/'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': {
                    std::optional<unsigned> code = hex4();
                    if (!code) {
                        fail("неверное \\u");
                        return std::nullopt;
                    }
                    // Суррогатная пара — один знак; одинокая половина — «�».
                    if (*code >= 0xD800U && *code <= 0xDBFFU && text_.substr(at_, 2) == "\\u") {
                        const std::size_t back = at_;
                        at_ += 2;
                        const std::optional<unsigned> low = hex4();
                        if (low && *low >= 0xDC00U && *low <= 0xDFFFU) {
                            code = 0x10000U + ((*code - 0xD800U) << 10U) + (*low - 0xDC00U);
                        } else {
                            at_ = back;
                            code = 0xFFFDU;
                        }
                    } else if (*code >= 0xD800U && *code <= 0xDFFFU) {
                        code = 0xFFFDU;
                    }
                    append_utf8(out, *code);
                    break;
                }
                default: fail("неверное экранирование"); return std::nullopt;
            }
        }
        fail("строка не закрыта");
        return std::nullopt;
    }

    std::string_view text_;
    std::size_t at_ = 0;
    std::string problem_;
};

void write_string(std::string& out, std::string_view s) {
    out += '"';
    for (const char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20U)
                    out += std::format("\\u{:04x}", static_cast<unsigned>(c));
                else
                    out += c;
        }
    }
    out += '"';
}

void write_scalar(std::string& out, const Json& v) {
    switch (v.kind()) {
        case Json::Kind::Null: out += "null"; break;
        case Json::Kind::Bool: out += v.as_bool().value_or(false) ? "true" : "false"; break;
        case Json::Kind::Number: {
            const double d = v.as_number().value_or(0.0);
            // Целое — без точки и порядка: так его ждут параметры операций.
            if (d == std::trunc(d) && std::abs(d) < 1e15)
                out += std::format("{}", static_cast<long long>(d));
            else
                out += std::format("{}", d);
            break;
        }
        case Json::Kind::String: write_string(out, *v.as_string()); break;
        case Json::Kind::Array:
        case Json::Kind::Object: break;
    }
}

}  // namespace

std::optional<Json> parse_json(std::string_view text, JsonError& error) {
    return Parser(text).document(error);
}

std::optional<Json> parse_json(std::string_view text, std::string* error) {
    JsonError e;
    std::optional<Json> value = parse_json(text, e);
    if (!value && error != nullptr)
        *error = std::format("{} (байт {})", e.problem, e.at);  // не переводится
    return value;
}

std::string write_json(const Json& value) {
    // Открытый массив или объект и номер следующего элемента.
    struct Open {
        const Json* value;
        std::size_t next;
    };
    std::string out;
    std::vector<Open> open;
    const Json* current = &value;
    while (true) {
        if (current != nullptr) {
            if (current->kind() == Json::Kind::Array) {
                out += '[';
                open.push_back({.value = current, .next = 0});
            } else if (current->kind() == Json::Kind::Object) {
                out += '{';
                open.push_back({.value = current, .next = 0});
            } else {
                write_scalar(out, *current);
            }
            current = nullptr;
        }
        if (open.empty()) return out;
        Open& top = open.back();
        const bool is_array = top.value->kind() == Json::Kind::Array;
        const std::size_t size = is_array ? top.value->items().size() : top.value->members().size();
        if (top.next == size) {
            out += is_array ? ']' : '}';
            open.pop_back();
            continue;
        }
        if (top.next > 0) out += ',';
        if (is_array) {
            current = &top.value->items()[top.next];
        } else {
            const JsonMember& m = top.value->members()[top.next];
            write_string(out, m.key);
            out += ':';
            current = &m.value;
        }
        ++top.next;
    }
}

}  // namespace aim::core
