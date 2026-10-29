#include "core/scenario_code.h"

#include <algorithm>
#include <format>
#include <utility>

#include "core/json.h"
#include "core/lang.h"
#include "core/option_specs.h"
#include "core/text.h"

namespace aim::core {

CodePlace place_of(std::string_view text, std::size_t at) {
    CodePlace p{.at = std::min(at, text.size()), .line = 1, .column = 1};
    for (std::size_t i = 0; i < p.at; ++i) {
        const auto u = static_cast<unsigned char>(text[i]);
        if (text[i] == '\n') {
            ++p.line;
            p.column = 1;
        } else if ((u & 0xC0U) != 0x80U) {
            ++p.column;  // продолжение знака UTF-8 — не столбец
        }
    }
    return p;
}

namespace {

// ---- Запись ----

// Значение края правила «Усложнять» (D-100): слово у дальности и
// перебежки, иначе число.
Json adapt_value_json(AdaptOption o, int value) {
    if (o == AdaptOption::Range || o == AdaptOption::Dash)
        return Json::string(adapt_word(o, value));
    return Json::number(value);
}

Json variant_json(const MeasureOptions& o) {
    Json out = Json::object();
    for (const OptionSpec& s : option_specs())
        if (spec_applies(o, s)) out.set(std::string(s.key), option_value_json(o, s));
    return out;
}

Json stage_json(const Stage& s) {
    Json out = Json::object();
    const bool pass = s.pass_accuracy > 0 || s.pass_reaction_ms > 0 || s.pass_hold > 0;
    if (pass) {
        Json& p = out.set("pass", Json::object());
        if (s.pass_accuracy > 0) p.set("accuracy", Json::number(s.pass_accuracy));
        if (s.pass_reaction_ms > 0) p.set("reaction_ms", Json::number(s.pass_reaction_ms));
        if (s.pass_hold > 0) p.set("hold", Json::number(s.pass_hold));
    }
    // Попытки без условия ни на что не влияют: пишутся, только если заданы.
    if (pass || s.attempts != kDefaultAttempts) out.set("attempts", Json::number(s.attempts));
    if (const std::optional<AdaptOption> o = s.adapt.option) {
        Json& r = out.set("ramp", Json::object());
        r.set("option", Json::string(std::string(adapt_key(*o))));
        r.set("easy", adapt_value_json(*o, s.adapt.easy));
        r.set("hard", adapt_value_json(*o, s.adapt.hard));
        r.set("steps", Json::number(s.adapt.steps));
    }
    Json& variants = out.set("variants", Json::array());
    for (const MeasureOptions& v : s.variants)
        variants.push(variant_json(v));
    return out;
}

Json code_json(std::string_view name, std::span<const Stage> stages, const ScenarioAbout& about) {
    ScenarioAbout a = about;
    (void)reset_out_of_range(a);
    Json out = Json::object();
    out.set("dpaim", Json::number(kCodeVersion));
    out.set("name", Json::string(clean_name(name)));
    out.set("version", Json::number(a.version));
    out.set("difficulty", Json::string(std::string(difficulty_word(a.difficulty))));
    if (!a.description.empty()) out.set("description", Json::string(a.description));
    if (!a.tags.empty()) {
        Json& tags = out.set("tags", Json::array());
        for (const std::string& t : a.tags)
            tags.push(Json::string(t));
    }
    if (!a.author.empty()) out.set("author", Json::string(a.author));
    Json& list = out.set("stages", Json::array());
    for (const Stage& s : stages)
        list.push(stage_json(s));
    return out;
}

bool is_container(const Json& v) {
    return v.kind() == Json::Kind::Array || v.kind() == Json::Kind::Object;
}

// Объект или массив в одну строку — если в нём нет непустых вложенных.
std::optional<std::string> inline_form(const Json& v) {
    const bool array = v.kind() == Json::Kind::Array;
    std::string out(1, array ? '[' : '{');
    const auto part = [&](const Json& item) {
        if (is_container(item) && !(item.items().empty() && item.members().empty())) return false;
        if (out.size() > 1) out += ", ";
        out += write_json(item);
        return true;
    };
    if (array) {
        for (const Json& item : v.items())
            if (!part(item)) return std::nullopt;
    } else {
        for (const JsonMember& m : v.members()) {
            if (out.size() > 1) out += ", ";
            out += write_json(Json::string(m.key)) + ": ";
            const std::size_t mark = out.size();
            if (!part(m.value)) return std::nullopt;
            // part ставит запятую сам — у члена она уже стоит перед ключом.
            if (out.compare(mark, 2, ", ") == 0) out.erase(mark, 2);
        }
    }
    out += array ? ']' : '}';
    return out;
}

// Автоформат (D-111): отступ два пробела, член — с новой строки; объект и
// массив без вложенных, который влезает в kCodeWidth, — в строку. Без
// рекурсии — своим стеком, как write_json.
std::string format_json(const Json& root, std::string_view newline) {
    struct Open {
        const Json* value;
        std::size_t next;
        int indent;
    };
    std::string out;
    std::vector<Open> open;
    const auto emit = [&](const Json& v, int indent, int column) {
        if (!is_container(v)) {
            out += write_json(v);
            return;
        }
        if (const std::optional<std::string> line = inline_form(v);
            line && column + utf8_length(*line) + 1 <= kCodeWidth) {
            out += *line;
            return;
        }
        out += v.kind() == Json::Kind::Array ? '[' : '{';
        open.push_back({.value = &v, .next = 0, .indent = indent});
    };
    emit(root, 0, 0);
    while (!open.empty()) {
        Open& top = open.back();
        const bool array = top.value->kind() == Json::Kind::Array;
        const std::size_t size = array ? top.value->items().size() : top.value->members().size();
        const int indent = top.indent;
        if (top.next == size) {
            out += newline;
            out.append(static_cast<std::size_t>(indent), ' ');
            out += array ? ']' : '}';
            open.pop_back();
            continue;
        }
        if (top.next > 0) out += ',';
        out += newline;
        const int column_start = indent + 2;
        out.append(static_cast<std::size_t>(column_start), ' ');
        int column = column_start;
        const Json* child = nullptr;
        if (array) {
            child = &top.value->items()[top.next];
        } else {
            const JsonMember& m = top.value->members()[top.next];
            const std::string key = write_json(Json::string(m.key)) + ": ";
            out += key;
            column += utf8_length(key);
            child = &m.value;
        }
        ++top.next;  // до emit: он может положить в стек новый и сдвинуть top
        emit(*child, indent + 2, column);
    }
    out += newline;
    return out;
}

// ---- Разбор ----

std::string joined(const std::vector<std::string_view>& parts) {
    std::string out;
    for (const std::string_view p : parts) {
        if (!out.empty()) out += ", ";
        out += p;
    }
    return out;
}

class Reader {
public:
    // Метка BOM (Блокнот) — мимо: место — в тексте без неё.
    Reader(std::string_view text, CodeMode mode) : text_(without_bom(text)), mode_(mode) {}

    ScenarioCode read() {
        JsonError e;
        const std::optional<Json> doc = parse_json(text_, e);
        if (!doc) {
            code_.error = CodeError{.place = place_of(text_, e.at),
                                    .message = trf("Код не читается: {}", tr(e.problem))};
            return std::move(code_);
        }
        if (doc->kind() != Json::Kind::Object) {
            fatal(doc->offset(), tr("Код сценария — объект: { … }"));
            return std::move(code_);
        }
        const Json* version = doc->find("dpaim");
        if (version == nullptr) {
            fatal(0, tr("Нет версии: первым ключом — \"dpaim\": 1"));
            return std::move(code_);
        }
        if (version->as_int() != kCodeVersion) {
            fatal(version->offset(),
                  trf("«dpaim» — версия кода; программа знает {}", kCodeVersion));
            return std::move(code_);
        }
        bool named = false;
        bool staged = false;
        for (const JsonMember& m : doc->members()) {
            if (stop()) break;
            const Json& v = m.value;
            if (m.key == "dpaim") continue;
            if (m.key == "name") {
                named = true;
                read_name(v);
            } else if (m.key == "version") {
                const std::optional<int> n = v.as_int();
                if (n && *n >= 1)
                    code_.about.version = *n;
                else
                    problem(v.offset(), tr("«version» — целое от 1"), "version");
            } else if (m.key == "difficulty") {
                read_difficulty(v);
            } else if (m.key == "description") {
                code_.about.description = text_value(v, "description", kMaxDescription);
            } else if (m.key == "tags") {
                read_tags(v);
            } else if (m.key == "author") {
                code_.about.author = text_value(v, "author", kMaxAuthor);
            } else if (m.key == "stages") {
                staged = true;
                read_stages(v);
            } else {
                unknown(m,
                        {"dpaim", "name", "version", "difficulty", "description", "tags", "author",
                         "stages"},
                        m.key);
            }
        }
        if (!stop() && !named) problem(0, tr("Нет имени: «name»"), "name");
        if (!stop() && !staged) problem(0, tr("Нет этапов: «stages»"), "stages");
        code_.ok = !code_.stages.empty() && !code_.error;
        if (code_.stages.empty() && !code_.error)
            code_.error = CodeError{.place = place_of(text_, 0),
                                    .message = std::string(tr("Нет этапов: «stages»"))};
        return std::move(code_);
    }

private:
    [[nodiscard]] bool strict() const { return mode_ == CodeMode::Strict; }
    // Строго — после первой ошибки дальше не читать.
    [[nodiscard]] bool stop() const { return strict() && code_.error.has_value(); }

    // Не код этой версии — не годится и мягко.
    void fatal(std::size_t at, std::string_view message) {
        code_.error = CodeError{.place = place_of(text_, at), .message = std::string(message)};
    }

    // Значение не то: строго — ошибка (первая), мягко — по умолчанию и в
    // reset.
    void problem(std::size_t at, std::string_view message, std::string path) {
        if (strict()) {
            if (!code_.error)
                code_.error =
                    CodeError{.place = place_of(text_, at), .message = std::string(message)};
        } else {
            code_.reset.push_back(std::move(path));
        }
    }

    void unknown(const JsonMember& m, const std::vector<std::string_view>& known,
                 std::string path) {
        problem(m.offset, trf("Незнакомый ключ «{}»; здесь можно: {}", m.key, joined(known)),
                std::move(path));
    }

    void read_name(const Json& v) {
        const std::string* s = v.as_string();
        if (s == nullptr) {
            problem(v.offset(), tr("«name» — строка"), "name");
            return;
        }
        if (utf8_length(*s) > kMaxScenarioName)
            problem(v.offset(), trf("Имя — не длиннее {} знаков", kMaxScenarioName), "name");
        code_.name = clean_name(*s);
        if (code_.name.empty()) problem(v.offset(), tr("Имя пустое"), "name");
    }

    void read_difficulty(const Json& v) {
        const std::string* s = v.as_string();
        const std::optional<Difficulty> d =
            s != nullptr ? parse_difficulty(*s) : std::optional<Difficulty>{};
        if (d) {
            code_.about.difficulty = *d;
            return;
        }
        std::vector<std::string_view> words;
        words.reserve(kDifficulties);
        for (int i = 0; i < kDifficulties; ++i)
            words.push_back(difficulty_word(static_cast<Difficulty>(i)));
        problem(v.offset(), trf("«difficulty» — одно из: {}", joined(words)), "difficulty");
    }

    // Строка не длиннее limit знаков; не то — пусто или обрезанная.
    std::string text_value(const Json& v, std::string_view key, int limit) {
        const std::string* s = v.as_string();
        if (s == nullptr) {
            problem(v.offset(), trf("«{}» — строка", key), std::string(key));
            return {};
        }
        if (utf8_length(*s) > limit)
            problem(v.offset(), trf("«{}» — не длиннее {} знаков", key, limit), std::string(key));
        return clean_text(*s, limit);
    }

    void read_tags(const Json& v) {
        if (v.kind() != Json::Kind::Array) {
            problem(v.offset(), tr("«tags» — список строк: [\"…\", \"…\"]"), "tags");
            return;
        }
        if (std::cmp_greater(v.items().size(), kMaxTags))
            problem(v.offset(), trf("Меток — не больше {}", kMaxTags), "tags");
        std::string all;
        for (const Json& t : v.items()) {
            const std::string* s = t.as_string();
            if (s == nullptr) {
                problem(t.offset(), tr("Метка — строка"), "tags");
                continue;
            }
            if (utf8_length(*s) > kMaxTagChars)
                problem(t.offset(), trf("Метка — не длиннее {} знаков", kMaxTagChars), "tags");
            if (!all.empty()) all += ", ";
            all += *s;
        }
        code_.about.tags = parse_tags(all);
    }

    void read_stages(const Json& v) {
        if (v.kind() != Json::Kind::Array || v.items().empty()) {
            problem(v.offset(), tr("«stages» — список этапов: [{ … }]"), "stages");
            return;
        }
        if (std::cmp_greater(v.items().size(), kMaxStages))
            problem(v.items()[kMaxStages].offset(), trf("Этапов — не больше {}", kMaxStages),
                    "stages");
        for (std::size_t i = 0; i < v.items().size() && std::cmp_less(i, kMaxStages); ++i) {
            if (stop()) return;
            if (std::optional<Stage> s = read_stage(v.items()[i], static_cast<int>(i) + 1))
                code_.stages.push_back(std::move(*s));
        }
    }

    // Целое в границах lo…hi и к шагу step (0 — «без условия» — можно);
    // не то — пусто.
    std::optional<int> bounded(const Json& v, int lo, int hi, int step, std::string_view key,
                               const std::string& path) {
        const std::optional<int> n = v.as_int();
        if (n && (*n == 0 || (*n >= lo && *n <= hi)) && *n % step == 0) return n;
        problem(v.offset(),
                step > 1 ? trf("«{}» — 0 (без условия) или от {} до {} шагом {}", key, lo, hi, step)
                         : trf("«{}» — целое от {} до {}", key, lo, hi),
                path);
        return std::nullopt;
    }

    void read_pass(const Json& v, Stage& s, const std::string& path) {
        if (v.kind() != Json::Kind::Object) {
            problem(v.offset(), tr("«pass» — объект: {\"accuracy\": 80}"), path + ".pass");
            return;
        }
        for (const JsonMember& m : v.members()) {
            const std::string at = path + ".pass." + m.key;
            if (m.key == "accuracy") {
                s.pass_accuracy = bounded(m.value, kPassAccuracyStep, kMaxPassAccuracy,
                                          kPassAccuracyStep, m.key, at)
                                      .value_or(0);
            } else if (m.key == "reaction_ms") {
                s.pass_reaction_ms = bounded(m.value, kMinPassReactionMs, kMaxPassReactionMs,
                                             kPassReactionStepMs, m.key, at)
                                         .value_or(0);
            } else if (m.key == "hold") {
                s.pass_hold =
                    bounded(m.value, kPassHoldStep, kMaxPassHold, kPassHoldStep, m.key, at)
                        .value_or(0);
            } else {
                unknown(m, {"accuracy", "reaction_ms", "hold"}, at);
            }
        }
    }

    // Край правила: слово у дальности и перебежки, иначе число.
    std::optional<int> ramp_end(const Json& v, AdaptOption o) {
        if (const std::string* s = v.as_string()) return parse_adapt_value(o, *s);
        if (const std::optional<int> n = v.as_int())
            return parse_adapt_value(o, std::to_string(*n));
        return std::nullopt;
    }

    void read_ramp(const Json& v, Stage& s, const std::string& path) {
        const std::string at = path + ".ramp";
        if (v.kind() != Json::Kind::Object) {
            problem(v.offset(), tr("«ramp» — объект: {\"option\": …, \"easy\": …, …}"), at);
            return;
        }
        const Json* option = v.find("option");
        const std::string* key = option != nullptr ? option->as_string() : nullptr;
        const std::optional<AdaptOption> o = key != nullptr ? parse_adapt_key(*key) : std::nullopt;
        if (!o) {
            std::vector<std::string_view> keys;
            keys.reserve(kAdaptOptions);
            for (int i = 0; i < kAdaptOptions; ++i)
                keys.push_back(adapt_key(static_cast<AdaptOption>(i)));
            problem(option != nullptr ? option->offset() : v.offset(),
                    trf("«option» — одно из: {}", joined(keys)), at);
            return;
        }
        Adaptation a{.option = o, .easy = 0, .hard = 0, .steps = kDefaultAdaptSteps};
        bool easy = false;
        bool hard = false;
        for (const JsonMember& m : v.members()) {
            if (m.key == "option") continue;
            if (m.key == "easy" || m.key == "hard") {
                const std::optional<int> end = ramp_end(m.value, *o);
                if (!end) {
                    problem(m.value.offset(), trf("«{}» — значение опции «{}»", m.key, *key), at);
                    return;
                }
                (m.key == "easy" ? a.easy : a.hard) = *end;
                (m.key == "easy" ? easy : hard) = true;
            } else if (m.key == "steps") {
                const std::optional<int> n = m.value.as_int();
                if (!n || *n < kMinAdaptSteps || *n > kMaxAdaptSteps) {
                    problem(m.value.offset(),
                            trf("«steps» — целое от {} до {}", kMinAdaptSteps, kMaxAdaptSteps), at);
                    return;
                }
                a.steps = *n;
            } else {
                unknown(m, {"option", "easy", "hard", "steps"}, at);
            }
        }
        if (!easy || !hard) {
            problem(v.offset(), tr("У «ramp» — оба края: «easy» и «hard»"), at);
            return;
        }
        // Края — в границах опции и к шагу, не равны (reset_out_of_range).
        Adaptation probe = a;
        if (reset_out_of_range(probe) > 0) {
            const AdaptLimits l = adapt_limits(*o);
            problem(v.offset(),
                    trf("Края «ramp» — от {} до {} шагом {}, разные; ступеней — не больше значений "
                        "между ними",
                        adapt_word(*o, l.min), adapt_word(*o, l.max), l.step),
                    at);
            return;
        }
        s.adapt = a;
    }

    MeasureOptions read_variant(const Json& v, const std::string& path) {
        MeasureOptions o;
        if (v.kind() != Json::Kind::Object) {
            problem(v.offset(), tr("Вариант — объект опций: {\"stimulus\": \"target\", …}"), path);
            return o;
        }
        for (const JsonMember& m : v.members()) {
            if (stop()) break;
            const std::string at = path + "." + m.key;
            const OptionSpec* s = find_option_spec(m.key);
            if (s == nullptr) {
                std::vector<std::string_view> keys;
                for (const OptionSpec& k : option_specs())
                    keys.push_back(k.key);
                unknown(m, keys, at);
                continue;
            }
            std::optional<std::string> word;
            switch (s->type) {
                case OptionType::Word: {
                    const std::string* w = m.value.as_string();
                    const std::vector<std::string_view> words = spec_words(*s);
                    if (w != nullptr && std::ranges::find(words, *w) != words.end())
                        word = *w;
                    else
                        problem(m.value.offset(), trf("«{}» — одно из: {}", m.key, joined(words)),
                                at);
                    break;
                }
                case OptionType::Flag:
                    if (const std::optional<bool> b = m.value.as_bool())
                        word = *b ? "1" : "0";
                    else
                        problem(m.value.offset(), trf("«{}» — true или false", m.key), at);
                    break;
                case OptionType::Number:
                    if (const std::optional<int> n = m.value.as_int();
                        n && *n >= s->min && *n <= s->max)
                        word = std::to_string(*n);
                    else
                        problem(m.value.offset(),
                                trf("«{}» — целое от {} до {}", m.key, s->min, s->max), at);
                    break;
            }
            if (word) (void)apply_option(s->key, *word, o);
        }
        return o;
    }

    std::optional<Stage> read_stage(const Json& v, int n) {
        const std::string path = std::format("stage.{}", n);
        if (v.kind() != Json::Kind::Object) {
            problem(v.offset(), tr("Этап — объект: {\"variants\": [ … ]}"), path);
            return std::nullopt;
        }
        Stage s;
        s.variants.clear();
        bool varied = false;
        for (const JsonMember& m : v.members()) {
            if (stop()) return std::nullopt;
            const Json& value = m.value;
            if (m.key == "pass") {
                read_pass(value, s, path);
            } else if (m.key == "attempts") {
                const std::optional<int> a = value.as_int();
                if (a && *a >= kMinAttempts && *a <= kMaxAttempts)
                    s.attempts = *a;
                else
                    problem(value.offset(),
                            trf("«attempts» — целое от {} до {}", kMinAttempts, kMaxAttempts),
                            path + ".attempts");
            } else if (m.key == "ramp") {
                read_ramp(value, s, path);
            } else if (m.key == "variants") {
                varied = true;
                if (value.kind() != Json::Kind::Array || value.items().empty()) {
                    problem(value.offset(), tr("«variants» — список вариантов: [{ … }]"), path);
                    continue;
                }
                if (std::cmp_greater(value.items().size(), kMaxVariants))
                    problem(value.items()[kMaxVariants].offset(),
                            trf("Вариантов в этапе — не больше {}", kMaxVariants), path);
                for (std::size_t i = 0; i < value.items().size() && std::cmp_less(i, kMaxVariants);
                     ++i)
                    s.variants.push_back(
                        read_variant(value.items()[i], std::format("{}.variant.{}", path, i + 1)));
            } else {
                unknown(m, {"pass", "attempts", "ramp", "variants"}, path + "." + m.key);
            }
        }
        if (!varied) problem(v.offset(), tr("Нет вариантов этапа: «variants»"), path);
        if (s.variants.empty()) return std::nullopt;
        // Прочее — к границам, как у файла (reset_out_of_range).
        if (reset_out_of_range(s) > 0) problem(v.offset(), tr("Этап вне границ"), path);
        return s;
    }

    std::string_view text_;
    CodeMode mode_;
    ScenarioCode code_;
};

}  // namespace

std::string write_scenario_code(std::string_view name, std::span<const Stage> stages,
                                const ScenarioAbout& about, std::string_view newline) {
    return format_json(code_json(name, stages, about), newline);
}

ScenarioCode read_scenario_code(std::string_view text, CodeMode mode) {
    return Reader(text, mode).read();
}

FormattedCode format_scenario_code(std::string_view text, std::string_view newline) {
    ScenarioCode code = read_scenario_code(text, CodeMode::Strict);
    if (!code.ok) return {.text = std::string(text), .error = std::move(code.error)};
    return {.text = write_scenario_code(code.name, code.stages, code.about, newline), .error = {}};
}

}  // namespace aim::core
