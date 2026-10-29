#include "core/code_assist.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <utility>

#include "core/adaptive.h"
#include "core/json.h"
#include "core/lang.h"
#include "core/option_specs.h"
#include "core/scenarios.h"

namespace aim::core {

namespace {

// ---- Куски кода ----

bool space(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}
bool punct(char c) {
    return c == '{' || c == '}' || c == '[' || c == ']' || c == ':' || c == ',';
}

// Кусок текста: строка ('"'), слово ('w') или знак (он сам).
struct Lexeme {
    std::size_t begin = 0;
    std::size_t end = 0;
    char kind = 0;
    bool closed = true;  // строка с закрывающей кавычкой
};

// Кусок, что начинается в at (пробелы не пропускаются).
Lexeme lexeme_at(std::string_view s, std::size_t at) {
    Lexeme l{.begin = at, .end = at + 1, .kind = s[at]};
    if (s[at] == '"') {
        std::size_t j = at + 1;
        while (j < s.size() && s[j] != '"' && s[j] != '\n')
            j += s[j] == '\\' ? 2U : 1U;
        j = std::min(j, s.size());
        l.closed = j < s.size() && s[j] == '"';
        l.end = l.closed ? j + 1 : j;
    } else if (!punct(s[at])) {
        std::size_t j = at;
        while (j < s.size() && !space(s[j]) && !punct(s[j]) && s[j] != '"')
            ++j;
        l.kind = 'w';
        l.end = j;
    }
    return l;
}

// Следующий кусок с i; нет — false. i — за ним.
bool next_lexeme(std::string_view s, std::size_t& i, Lexeme& out) {
    while (i < s.size() && space(s[i]))
        ++i;
    if (i >= s.size()) return false;
    out = lexeme_at(s, i);
    i = out.end;
    return true;
}

// Первый непробельный знак с at; нет — 0.
char next_visible(std::string_view s, std::size_t at) {
    while (at < s.size() && space(s[at]))
        ++at;
    return at < s.size() ? s[at] : '\0';
}

// Последний непробельный знак до at; нет — 0.
char prev_visible(std::string_view s, std::size_t at) {
    while (at > 0 && space(s[at - 1]))
        --at;
    return at > 0 ? s[at - 1] : '\0';
}

bool number_start(std::string_view w) {
    return !w.empty() && ((w[0] >= '0' && w[0] <= '9') ||
                          (w[0] == '-' && w.size() > 1 && w[1] >= '0' && w[1] <= '9'));
}

// ---- Разбор места курсора ----

struct Member {
    std::string key;
    std::string value;  // строка — без кавычек, слово — как есть, объект и список — пусто
    std::size_t key_at = 0;
};

// Открытый объект или список.
struct Frame {
    bool object = true;
    std::string parent;  // ключ в объекте-родителе
    int place = -1;      // номер в списке-родителе
    int index = 0;       // у списка: номер текущего элемента
    enum class Expect : std::uint8_t { Key, Colon, Value, Comma } expect = Expect::Key;
    std::string key;  // у объекта: ключ, чьё значение ждём
    std::size_t key_at = 0;
    std::vector<Member> members;
};

// Терпимый разбор: что ни придёт — состояние сдвигается, ошибки нет.
class Scanner {
public:
    explicit Scanner(std::string_view text) : text_(text) {}

    [[nodiscard]] const std::vector<Frame>& frames() const { return frames_; }

    // Кусок l; закрылся объект или список уровня watch — его члены — в
    // closed.
    void feed(const Lexeme& l, std::size_t watch, std::vector<Member>* closed) {
        if (frames_.empty()) {
            if (l.kind == '{' || l.kind == '[') open(l.kind == '{');
            return;
        }
        Frame& top = frames_.back();
        switch (l.kind) {
            case '{':
            case '[':
                value_started(top, "");
                open(l.kind == '{');
                return;
            case '}':
            case ']':
                if (closed != nullptr && frames_.size() == watch + 1) *closed = top.members;
                frames_.pop_back();
                if (!frames_.empty()) frames_.back().expect = Frame::Expect::Comma;
                return;
            case ':':
                if (top.object && top.expect == Frame::Expect::Colon)
                    top.expect = Frame::Expect::Value;
                return;
            case ',':
                if (top.object) {
                    top.expect = Frame::Expect::Key;
                } else {
                    ++top.index;
                    top.expect = Frame::Expect::Value;
                }
                return;
            default: break;
        }
        // Строка или слово.
        const std::string_view raw = text_.substr(l.begin, l.end - l.begin);
        std::string word(raw);
        if (l.kind == '"') word = std::string(raw.substr(1, raw.size() - (l.closed ? 2 : 1)));
        if (top.object && top.expect != Frame::Expect::Value) {
            // Ключ — и там, где ждали запятую: её забыли.
            top.key = word;
            top.key_at = l.begin;
            top.expect = Frame::Expect::Colon;
            return;
        }
        value_started(top, word);
        top.expect = Frame::Expect::Comma;
    }

private:
    void open(bool object) {
        Frame f;
        f.object = object;
        f.expect = object ? Frame::Expect::Key : Frame::Expect::Value;
        if (!frames_.empty()) {
            const Frame& parent = frames_.back();
            if (parent.object) {
                f.parent = parent.key;
            } else {
                f.place = parent.index;
            }
        }
        frames_.push_back(std::move(f));
    }

    static void value_started(Frame& top, std::string value) {
        if (top.object) {
            if (top.expect != Frame::Expect::Value) return;
            top.members.push_back(
                {.key = top.key, .value = std::move(value), .key_at = top.key_at});
        }
        top.expect = Frame::Expect::Comma;
    }

    std::string_view text_;
    std::vector<Frame> frames_;
};

// Область по открытым объектам и спискам.
CodeScope scope_of(const std::vector<Frame>& f, int& stage, int& variant) {
    stage = -1;
    variant = -1;
    if (f.empty() || !f[0].object) return CodeScope::None;
    if (f.size() == 1) return CodeScope::Root;
    if (f[1].object) return CodeScope::None;
    if (f.size() == 2) {
        if (f[1].parent == "stages") return CodeScope::Stages;
        return f[1].parent == "tags" ? CodeScope::Tags : CodeScope::None;
    }
    if (f[1].parent != "stages" || !f[2].object) return CodeScope::None;
    stage = f[2].place;
    if (f.size() == 3) return CodeScope::Stage;
    if (f[3].object) {
        if (f.size() != 4) return CodeScope::None;
        if (f[3].parent == "pass") return CodeScope::Pass;
        return f[3].parent == "ramp" ? CodeScope::Ramp : CodeScope::None;
    }
    if (f[3].parent != "variants") return CodeScope::None;
    if (f.size() == 4) return CodeScope::Variants;
    if (f.size() == 5 && f[4].object) {
        variant = f[4].place;
        return CodeScope::Variant;
    }
    return CodeScope::None;
}

void snapshot(CodeContext& ctx, std::string_view text, std::size_t caret, const Scanner& scan,
              const Lexeme* at) {
    const std::vector<Frame>& frames = scan.frames();
    ctx.scope = scope_of(frames, ctx.stage, ctx.variant);
    ctx.from = caret;
    ctx.to = caret;
    if (frames.empty()) return;
    const Frame& top = frames.back();
    if (at != nullptr) {
        ctx.from = at->begin;
        ctx.to = at->end;
        const std::size_t skip = at->kind == '"' ? 1 : 0;
        ctx.prefix = std::string(text.substr(at->begin + skip, caret - at->begin - skip));
    }
    if (top.object && top.expect != Frame::Expect::Value && top.expect != Frame::Expect::Colon) {
        ctx.key = true;
        ctx.comma_before = top.expect == Frame::Expect::Comma;
        ctx.comma_after = next_visible(text, ctx.to) == '"';
    } else if (top.object && top.expect == Frame::Expect::Value) {
        ctx.name = top.key;
    }
}

// Опции варианта из его прочитанных членов.
MeasureOptions options_of(const std::vector<std::pair<std::string, std::string>>& members) {
    MeasureOptions o;
    for (const auto& [key, value] : members) {
        const std::string word = value == "true" ? "1" : value == "false" ? "0" : value;
        (void)apply_option(key, word, o);
    }
    return o;
}

std::string_view member(const CodeContext& ctx, std::string_view key) {
    for (const auto& [k, v] : ctx.members)
        if (k == key) return v;
    return {};
}

// ---- Подсказки ----

std::string joined(const std::vector<std::string>& parts) {
    std::string out;
    for (const std::string& p : parts) {
        if (!out.empty()) out += ", ";
        out += p;
    }
    return out;
}

std::string about(std::string_view label, std::string_view bounds) {
    return std::format("{} · {}", label, bounds);
}

std::string int_bounds(int min, int max) {
    return trf("целое от {} до {}", min, max);
}

std::string step_bounds(int min, int max, int step, std::string_view unit = {}) {
    if (unit.empty()) return trf("от {} до {} шагом {}", min, max, step);
    return trf("от {} до {} {} шагом {}", min, max, unit, step);
}

std::string quoted(std::string_view s) {
    return write_json(Json::string(std::string(s)));
}

// Ключ объекта: подпись и границы игроку, значение по умолчанию — JSON.
struct KeyInfo {
    std::string key;
    std::string about;
    std::string value;
};

// Значение правила «Усложнять» в коде: слово у дальности и перебежки,
// иначе число (как write_scenario_code).
std::string ramp_value(AdaptOption o, int value) {
    if (o == AdaptOption::Range || o == AdaptOption::Dash) return quoted(adapt_word(o, value));
    return std::to_string(value);
}

std::string option_values(const MeasureOptions& o, const OptionSpec& s) {
    switch (s.type) {
        case OptionType::Word: {
            std::vector<std::string> labels;
            for (const std::string_view w : spec_words(s)) {
                MeasureOptions p = o;
                (void)apply_option(s.key, w, p);
                labels.push_back(option_value(p, s.row));
            }
            return joined(labels);
        }
        case OptionType::Flag: return std::string(tr("true или false"));
        case OptionType::Number: return int_bounds(s.min, s.max);
    }
    return {};
}

// Подпись опции: «Жизни» и «Время замера» — по своему ключу.
std::string_view option_title(MeasureOptions o, const OptionSpec& s) {
    if (s.key == "lives") o.ending = Ending::Lives;
    if (s.key == "duration_s") o.ending = Ending::Time;
    return option_label(o, s.row);
}

std::vector<KeyInfo> keys_of(const CodeContext& ctx) {
    std::vector<KeyInfo> out;
    switch (ctx.scope) {
        case CodeScope::Root: {
            std::vector<std::string> levels;
            levels.reserve(kDifficulties);
            for (int i = 0; i < kDifficulties; ++i)
                levels.emplace_back(difficulty_name(static_cast<Difficulty>(i)));
            out = {{"dpaim", std::string(tr("Версия кода — 1")), "1"},
                   {"name", std::string(tr("Имя сценария")), "\"\""},
                   {"version", std::string(tr("Версия сценария — целое от 1")), "1"},
                   {"difficulty", about(tr("Сложность"), joined(levels)), quoted("none")},
                   {"description", trf("Описание — до {} знаков", kMaxDescription), "\"\""},
                   {"tags", trf("Метки — до {}, по {} знаков", kMaxTags, kMaxTagChars), "[]"},
                   {"author", trf("Автор — до {} знаков", kMaxAuthor), "\"\""},
                   {"stages", trf("Этапы — до {}", kMaxStages), "[]"}};
            break;
        }
        case CodeScope::Stage:
            out = {{"pass", std::string(tr("Условие перехода: accuracy, reaction_ms, hold")), "{}"},
                   {"attempts",
                    about(stage_label(StageRow::Attempts), int_bounds(kMinAttempts, kMaxAttempts)),
                    std::to_string(kDefaultAttempts)},
                   {"ramp", std::string(tr("Усложнять: option, easy, hard, steps")), "{}"},
                   {"variants", trf("Варианты этапа — до {}, один из них случайно", kMaxVariants),
                    "[]"}};
            break;
        case CodeScope::Pass:
            out = {{"accuracy",
                    about(stage_label(StageRow::Accuracy),
                          step_bounds(kPassAccuracyStep, kMaxPassAccuracy, kPassAccuracyStep, "%")),
                    std::to_string(kAdaptAccuracy)},
                   {"reaction_ms",
                    about(stage_label(StageRow::Reaction),
                          step_bounds(kMinPassReactionMs, kMaxPassReactionMs, kPassReactionStepMs,
                                      tr("мс"))),
                    std::to_string(kDefaultPassReactionMs)},
                   {"hold",
                    about(stage_label(StageRow::Hold),
                          step_bounds(kPassHoldStep, kMaxPassHold, kPassHoldStep, "%")),
                    std::to_string(kAdaptHold)}};
            break;
        case CodeScope::Ramp: {
            std::vector<std::string> options;
            options.reserve(kAdaptOptions);
            for (int i = 0; i < kAdaptOptions; ++i)
                options.emplace_back(adapt_key(static_cast<AdaptOption>(i)));
            const AdaptOption o =
                parse_adapt_key(member(ctx, "option")).value_or(AdaptOption::Size);
            const Adaptation a = default_adaptation(o, MeasureOptions{});
            out = {{"option", about(tr("Опция"), joined(options)), quoted(adapt_key(o))},
                   {"easy", std::string(stage_label(StageRow::AdaptEasy)), ramp_value(o, a.easy)},
                   {"hard", std::string(stage_label(StageRow::AdaptHard)), ramp_value(o, a.hard)},
                   {"steps",
                    about(stage_label(StageRow::AdaptSteps),
                          int_bounds(kMinAdaptSteps, kMaxAdaptSteps)),
                    std::to_string(kDefaultAdaptSteps)}};
            break;
        }
        case CodeScope::Variant: {
            const MeasureOptions o = options_of(ctx.members);
            for (const OptionSpec& s : option_specs())
                if (spec_applies(o, s))
                    out.push_back({std::string(s.key),
                                   about(option_title(o, s), option_values(o, s)),
                                   write_json(option_value_json(o, s))});
            break;
        }
        case CodeScope::None:
        case CodeScope::Tags:
        case CodeScope::Stages:
        case CodeScope::Variants: break;
    }
    return out;
}

// Подсказка-значение.
struct ValueInfo {
    std::string label;
    std::string about;
    std::string insert;
    bool number = false;  // число: подсказка одна, с границами, набранное не отбирает
};

std::vector<ValueInfo> values_of(const CodeContext& ctx) {
    std::vector<ValueInfo> out;
    const std::string& name = ctx.name;
    const auto number = [&](int value, std::string bounds) {
        out.push_back({std::to_string(value), std::move(bounds), std::to_string(value), true});
    };
    switch (ctx.scope) {
        case CodeScope::Root:
            if (name == "difficulty") {
                for (int i = 0; i < kDifficulties; ++i) {
                    const auto d = static_cast<Difficulty>(i);
                    const std::string word(difficulty_word(d));
                    out.push_back({word, std::string(difficulty_name(d)), quoted(word)});
                }
            }
            if (name == "dpaim") number(kCodeVersion, std::string(tr("Версия кода — 1")));
            if (name == "version") number(1, std::string(tr("Версия сценария — целое от 1")));
            break;
        case CodeScope::Stage:
            if (name == "attempts")
                number(kDefaultAttempts, int_bounds(kMinAttempts, kMaxAttempts));
            break;
        case CodeScope::Pass:
            if (name == "accuracy")
                number(kAdaptAccuracy,
                       step_bounds(kPassAccuracyStep, kMaxPassAccuracy, kPassAccuracyStep, "%"));
            if (name == "reaction_ms")
                number(kDefaultPassReactionMs, step_bounds(kMinPassReactionMs, kMaxPassReactionMs,
                                                           kPassReactionStepMs, tr("мс")));
            if (name == "hold")
                number(kAdaptHold, step_bounds(kPassHoldStep, kMaxPassHold, kPassHoldStep, "%"));
            break;
        case CodeScope::Ramp: {
            if (name == "option") {
                for (int i = 0; i < kAdaptOptions; ++i) {
                    const auto o = static_cast<AdaptOption>(i);
                    const std::string key(adapt_key(o));
                    out.push_back({key, std::string(option_label(MeasureOptions{}, adapt_row(o))),
                                   quoted(key)});
                }
            }
            if (name == "steps")
                number(kDefaultAdaptSteps, int_bounds(kMinAdaptSteps, kMaxAdaptSteps));
            const std::optional<AdaptOption> o = parse_adapt_key(member(ctx, "option"));
            if ((name == "easy" || name == "hard") && o) {
                const AdaptLimits l = adapt_limits(*o);
                const Adaptation a = default_adaptation(*o, MeasureOptions{});
                if (*o == AdaptOption::Range || *o == AdaptOption::Dash) {
                    for (int v = l.min; v <= l.max; v += l.step) {
                        const std::string word = adapt_word(*o, v);
                        MeasureOptions p;
                        (void)apply_option(adapt_key(*o), word, p);
                        out.push_back({word, option_value(p, adapt_row(*o)), quoted(word)});
                    }
                } else {
                    number(name == "easy" ? a.easy : a.hard, step_bounds(l.min, l.max, l.step));
                }
            }
            break;
        }
        case CodeScope::Variant: {
            const OptionSpec* s = find_option_spec(name);
            if (s == nullptr) break;
            // Опции варианта — без набираемого значения: оно ещё не то.
            std::vector<std::pair<std::string, std::string>> others;
            for (const auto& m : ctx.members)
                if (m.first != name) others.push_back(m);
            const MeasureOptions o = options_of(others);
            if (s->type == OptionType::Number) {
                const std::string current = option_word(o, s->key);
                out.push_back({current, about(option_title(o, *s), int_bounds(s->min, s->max)),
                               current, true});
                break;
            }
            const std::vector<std::string_view> words =
                s->type == OptionType::Flag ? std::vector<std::string_view>{"true", "false"}
                                            : spec_words(*s);
            for (const std::string_view w : words) {
                MeasureOptions p = o;
                const std::string_view word = w == "true" ? "1" : w == "false" ? "0" : w;
                (void)apply_option(s->key, word, p);
                const std::string insert = s->type == OptionType::Flag ? std::string(w) : quoted(w);
                out.push_back({std::string(w), option_value(p, s->row), insert});
            }
            break;
        }
        case CodeScope::None:
        case CodeScope::Tags:
        case CodeScope::Stages:
        case CodeScope::Variants: break;
    }
    return out;
}

bool starts_with_folded(std::string_view s, std::string_view prefix) {
    if (prefix.size() > s.size()) return false;
    const auto fold = [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    for (std::size_t i = 0; i < prefix.size(); ++i)
        if (fold(s[i]) != fold(prefix[i])) return false;
    return true;
}

// Курсор после n непробельных знаков text.
std::size_t after_visible(std::string_view text, std::size_t n) {
    std::size_t at = 0;
    while (at < text.size() && n > 0) {
        if (!space(text[at])) --n;
        ++at;
    }
    return at;
}

}  // namespace

std::vector<CodeSpan> highlight_line(std::string_view line) {
    std::vector<CodeSpan> out;
    std::size_t i = 0;
    Lexeme l;
    while (next_lexeme(line, i, l)) {
        CodeToken token = CodeToken::Punct;
        if (l.kind == '"') {
            token = next_visible(line, l.end) == ':' ? CodeToken::Key : CodeToken::String;
        } else if (l.kind == 'w') {
            token = number_start(line.substr(l.begin, l.end - l.begin)) ? CodeToken::Number
                                                                        : CodeToken::Word;
        }
        out.push_back({.begin = l.begin, .end = l.end, .token = token});
    }
    return out;
}

std::pair<std::size_t, std::size_t> error_range(std::string_view text, std::size_t at) {
    if (at >= text.size()) return {text.size(), text.size()};
    if (space(text[at])) {
        std::size_t end = at + 1;
        while (end < text.size() && (static_cast<unsigned char>(text[end]) & 0xC0U) == 0x80U)
            ++end;
        return {at, end};
    }
    const Lexeme l = lexeme_at(text, at);
    return {l.begin, std::max(l.end, l.begin + 1)};
}

CodeContext code_context(std::string_view text, std::size_t caret) {
    caret = std::min(caret, text.size());
    CodeContext ctx;
    Scanner scan(text);
    std::size_t i = 0;
    Lexeme l;
    bool taken = false;
    std::size_t watch = 0;
    std::vector<Member> members;
    bool closed = false;
    const auto take = [&](const Lexeme* at) {
        snapshot(ctx, text, caret, scan, at);
        taken = true;
        watch = scan.frames().empty() ? 0 : scan.frames().size() - 1;
    };
    while (next_lexeme(text, i, l)) {
        if (!taken) {
            // Курсор внутри куска или на конце набираемого слова и строки.
            const bool inside =
                l.begin < caret &&
                (caret < l.end ||
                 (caret == l.end && (l.kind == 'w' || (l.kind == '"' && !l.closed))));
            if (inside) take(&l);
            if (!inside && l.begin >= caret) take(nullptr);
        }
        if (taken && scan.frames().empty()) break;
        const std::size_t before = scan.frames().size();
        scan.feed(l, watch, taken ? &members : nullptr);
        if (taken && scan.frames().size() < before && before == watch + 1) {
            closed = true;
            break;
        }
    }
    if (!taken) take(nullptr);
    if (!closed && watch < scan.frames().size()) members = scan.frames()[watch].members;
    for (Member& m : members)
        if (!ctx.key || m.key_at != ctx.from)
            ctx.members.emplace_back(std::move(m.key), std::move(m.value));
    return ctx;
}

std::vector<CodeHint> code_hints(std::string_view text, std::size_t caret) {
    const CodeContext ctx = code_context(text, caret);
    std::vector<CodeHint> out;
    if (ctx.key) {
        // Ключ уже с «:» — меняется только имя.
        const bool named = ctx.to > ctx.from && next_visible(text, ctx.to) == ':';
        for (KeyInfo& k : keys_of(ctx)) {
            if (!starts_with_folded(k.key, ctx.prefix)) continue;
            if (std::ranges::any_of(ctx.members, [&](const auto& m) { return m.first == k.key; }))
                continue;
            CodeHint h{.label = k.key,
                       .about = std::move(k.about),
                       .insert = {},
                       .from = ctx.from,
                       .to = ctx.to,
                       .caret = 0,
                       .select = 0};
            if (ctx.comma_before && prev_visible(text, ctx.from) != ',') h.insert = ", ";
            h.insert += quoted(k.key);
            if (named) {
                h.caret = h.insert.size();
            } else {
                h.insert += ": ";
                const bool empty = k.value == "\"\"" || k.value == "{}" || k.value == "[]";
                h.caret = h.insert.size() + (empty ? 1 : 0);
                h.select = empty ? 0 : k.value.size();
                h.insert += k.value;
                if (ctx.comma_after) h.insert += ",";
            }
            out.push_back(std::move(h));
        }
        return out;
    }
    if (ctx.name.empty()) return out;
    for (ValueInfo& v : values_of(ctx)) {
        if (!v.number && !starts_with_folded(v.label, ctx.prefix)) continue;
        CodeHint h{.label = std::move(v.label),
                   .about = std::move(v.about),
                   .insert = std::move(v.insert),
                   .from = ctx.from,
                   .to = ctx.to,
                   .caret = 0,
                   .select = 0};
        // Число — выделено: набор его заменит.
        h.caret = v.number ? 0 : h.insert.size();
        h.select = v.number ? h.insert.size() : 0;
        out.push_back(std::move(h));
    }
    return out;
}

void apply_hint(TextEdit& edit, const CodeHint& hint) {
    edit.select(hint.from, hint.to);
    edit.paste(hint.insert);
    edit.select(hint.from + hint.caret, hint.from + hint.caret + hint.select);
}

CodeChange insert_snippet(std::string_view text, std::size_t caret, Snippet snippet) {
    CodeChange out{.text = std::string(text), .caret = caret, .error = std::nullopt};
    ScenarioCode code = read_scenario_code(text, CodeMode::Strict);
    if (!code.ok) {
        out.error = code.error;
        return out;
    }
    const CodeContext ctx = code_context(text, caret);
    std::vector<Stage>& stages = code.stages;
    const std::size_t s = ctx.stage >= 0 && std::cmp_less(ctx.stage, stages.size())
                              ? static_cast<std::size_t>(ctx.stage)
                              : stages.size() - 1;
    Stage& stage = stages[s];
    const std::size_t v = ctx.variant >= 0 && std::cmp_less(ctx.variant, stage.variants.size())
                              ? static_cast<std::size_t>(ctx.variant)
                              : 0;
    const auto refuse = [&](std::string message) {
        out.error = CodeError{.place = place_of(text, caret), .message = std::move(message)};
        return out;
    };
    std::size_t target_stage = s;
    std::optional<std::size_t> target_variant;
    std::string_view target_key;
    switch (snippet) {
        case Snippet::Stage:
            if (std::cmp_greater_equal(stages.size(), kMaxStages))
                return refuse(trf("Этапов — не больше {}", kMaxStages));
            stages.insert(stages.begin() + static_cast<std::ptrdiff_t>(s) + 1,
                          stage_of(stage.variants[v]));
            target_stage = s + 1;
            break;
        case Snippet::Variant:
            if (std::cmp_greater_equal(stage.variants.size(), kMaxVariants))
                return refuse(trf("Вариантов в этапе — не больше {}", kMaxVariants));
            stage.variants.push_back(stage.variants[v]);
            target_variant = stage.variants.size() - 1;
            break;
        case Snippet::Condition:
            if (has_condition(stage)) return refuse(std::string(tr("У этапа уже есть условие")));
            set_default_condition(stage);
            target_key = "pass";
            break;
        case Snippet::Ramp:
            if (stage.adapt.active())
                return refuse(std::string(tr("У этапа уже есть «Усложнять»")));
            cycle_adaptation(stage, stage.variants[v]);
            if (!stage.adapt.active())
                return refuse(std::string(tr("У этого замера нечего усложнять")));
            target_key = "ramp";
            break;
    }
    out.text = write_scenario_code(code.name, stages, code.about);
    // Курсор — на новом: место — из разбора нового кода.
    out.caret = 0;
    if (const std::optional<Json> doc = parse_json(out.text)) {
        const Json* list = doc->find("stages");
        if (list != nullptr && target_stage < list->items().size()) {
            const Json& st = list->items()[target_stage];
            out.caret = st.offset();
            if (target_variant) {
                const Json* variants = st.find("variants");
                if (variants != nullptr && *target_variant < variants->items().size())
                    out.caret = variants->items()[*target_variant].offset();
            } else if (!target_key.empty()) {
                if (const Json* value = st.find(target_key)) out.caret = value->offset();
            }
        }
    }
    return out;
}

CodeChange format_code(std::string_view text, std::size_t caret) {
    FormattedCode f = format_scenario_code(text);
    if (f.error) return {.text = std::string(text), .caret = caret, .error = std::move(f.error)};
    caret = std::min(caret, text.size());
    const auto visible = static_cast<std::size_t>(
        std::ranges::count_if(text.substr(0, caret), [](char c) { return !space(c); }));
    std::size_t at = after_visible(f.text, visible);
    // Курсор стоял перед знаком — и теперь перед ним, а не перед отступом.
    if (caret < text.size() && !space(text[caret]))
        while (at < f.text.size() && space(f.text[at]))
            ++at;
    return {.text = std::move(f.text), .caret = at, .error = std::nullopt};
}

}  // namespace aim::core
