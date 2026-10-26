#include "core/scenario_ops.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <iterator>
#include <utility>

#include "core/lang.h"
#include "core/text.h"

namespace aim::core {

namespace {

enum class ValueType : std::uint8_t { Word, Flag, Number };

// Опция для модели: ключ файла сценария, строка конструктора, тип
// значения, слова или границы и что она значит.
struct OptionSpec {
    std::string_view key;
    OptionRow row;
    ValueType type;
    std::array<std::string_view, 5> words{};
    int min = 0;
    int max = 0;
    std::string_view about;
};

// Порядок — как строки конструктора (OptionRow).
constexpr std::array kOptionSpecs{
    OptionSpec{.key = "stimulus",
               .row = OptionRow::Stimulus,
               .type = ValueType::Word,
               .words = {"target", "screen", "peek", "sound"},
               .about = "what the player reacts to: target - targets on the field; screen - the "
                        "whole window changes color after a random pause; peek - an enemy comes "
                        "out from cover in a 3D scene (aim with the mouse as in CS2, shoot with "
                        "the left button); sound - a tone after a random pause"},
    OptionSpec{.key = "arena",
               .row = OptionRow::Arena,
               .type = ValueType::Word,
               .words = {"doorway", "yard", "doors", "ring", "facade"},
               .about = "3D scene: doorway - a wall with a doorway, the enemy peeks out of it; "
                        "yard - a yard with boxes at 5-50 m; doors - a wall with two doorways; "
                        "ring - eight boxes around the player, the enemy comes out to the side "
                        "or behind, out of view, and his steps are heard first (no prefire, no "
                        "cue); facade - a three-storey building 12 m ahead, the enemy peeks out of "
                        "a window on any floor"},
    OptionSpec{.key = "range",
               .row = OptionRow::Range,
               .type = ValueType::Word,
               .words = {"any", "near", "mid", "far"},
               .about = "yard: enemy distance - any, near 5-15 m, mid 15-30 m, far 30-50 m"},
    OptionSpec{.key = "dash",
               .row = OptionRow::Dash,
               .type = ValueType::Word,
               .words = {"none", "walk", "run", "knife"},
               .about = "yard: none - the enemy steps out from a box; walk, run, knife - runs "
                        "from box to box at 3, 5.5 or 6.4 m/s"},
    OptionSpec{.key = "wave",
               .row = OptionRow::Dash,
               .type = ValueType::Flag,
               .about = "yard without dash: all enemies (targets) come out at once from "
                        "different boxes; the measure is time per enemy - from the wave showing, "
                        "then from the previous hit; no prefire or cue"},
    OptionSpec{.key = "strafe",
               .row = OptionRow::Dash,
               .type = ValueType::Word,
               .words = {"none", "walk", "run"},
               .about = "yard without dash or wave: walk (2.5 m/s) or run (5 m/s) - one enemy "
                        "comes out and strafes left and right, reversing every 0.3-1 s; no "
                        "shooting: the measure is the share of time the crosshair stays on him "
                        "(higher is better) and the median time to get back on him after a "
                        "reversal; under 50 % counts as a missed enemy"},
    OptionSpec{.key = "action",
               .row = OptionRow::Action,
               .type = ValueType::Word,
               .words = {"click", "hover"},
               .about = "how a target is taken: click, or hover - keep the cursor on it (no "
                        "buttons, no bombs, no accuracy)"},
    OptionSpec{.key = "buttons",
               .row = OptionRow::Buttons,
               .type = ValueType::Word,
               .words = {"left", "color", "color4"},
               .about = "click targets: left - left button only; color - blue by left, red by "
                        "right; color4 - also green by mouse button 4, yellow by button 5"},
    OptionSpec{.key = "choice",
               .row = OptionRow::Buttons,
               .type = ValueType::Word,
               .words = {"left", "color", "color4"},
               .about = "screen: left - any button; color, color4 - the button by the signal "
                        "color, as with targets"},
    OptionSpec{.key = "moving",
               .row = OptionRow::Moving,
               .type = ValueType::Flag,
               .about = "targets move and bounce off the edges; in 3D the enemy moves"},
    OptionSpec{.key = "appear",
               .row = OptionRow::Appear,
               .type = ValueType::Word,
               .words = {"grow", "full"},
               .about = "grow - a target grows and shrinks; full - appears at full size"},
    OptionSpec{.key = "bombs",
               .row = OptionRow::Bombs,
               .type = ValueType::Flag,
               .about = "bombs (white cross) among targets: a click on one ends the measurement"},
    OptionSpec{.key = "size",
               .row = OptionRow::Size,
               .type = ValueType::Number,
               .min = kMinTargetSize,
               .max = kMaxTargetSize,
               .about = "peak target radius, px"},
    OptionSpec{.key = "lifetime_ms",
               .row = OptionRow::Lifetime,
               .type = ValueType::Number,
               .min = kMinLifetimeMs,
               .max = kMaxLifetimeMs,
               .about = "target lifetime, ms; in 3D - how long the enemy stays visible"},
    OptionSpec{.key = "targets",
               .row = OptionRow::Targets,
               .type = ValueType::Number,
               .min = kMinTargets,
               .max = kMaxTargets,
               .about = "targets on the field at once; in 3D - enemies at once, at most 3"},
    OptionSpec{.key = "walking",
               .row = OptionRow::Walking,
               .type = ValueType::Flag,
               .about = "3D: the player can walk with WASD"},
    OptionSpec{.key = "prefire",
               .row = OptionRow::Prefire,
               .type = ValueType::Flag,
               .about = "3D: the exit point is known in advance and marked at the cover edge"},
    OptionSpec{.key = "catch",
               .row = OptionRow::Catch,
               .type = ValueType::Flag,
               .about = "screen: catch trials - some trials have no signal, a click is an error"},
    OptionSpec{.key = "cue",
               .row = OptionRow::Cue,
               .type = ValueType::Flag,
               .about = "screen: a frame 0.5-1 s before the signal, some frames are false; 3D: "
                        "shadow and steps before the enemy comes out, 20 % are false"},
    OptionSpec{.key = "ending",
               .row = OptionRow::Ending,
               .type = ValueType::Word,
               .words = {"lives", "time"},
               .about = "the measurement ends when lives run out (each error costs one) or when "
                        "time is up"},
    OptionSpec{.key = "lives",
               .row = OptionRow::Amount,
               .type = ValueType::Number,
               .min = kMinLives,
               .max = kMaxLives,
               .about = "lives, when ending is lives"},
    OptionSpec{.key = "duration_s",
               .row = OptionRow::Amount,
               .type = ValueType::Number,
               .min = kMinDurationS,
               .max = kMaxDurationS,
               .about = "duration, s, when ending is time"},
    OptionSpec{.key = "speedup",
               .row = OptionRow::Speedup,
               .type = ValueType::Flag,
               .about = "targets live shorter every 10 hits; only when ending is lives"},
};

const OptionSpec* find_option(std::string_view key) {
    const auto it = std::ranges::find(kOptionSpecs, key, &OptionSpec::key);
    return it == kOptionSpecs.end() ? nullptr : &*it;
}

// Слова опции — непустые.
std::vector<std::string_view> words_of(const OptionSpec& s) {
    std::vector<std::string_view> out;
    for (const std::string_view w : s.words)
        if (!w.empty()) out.push_back(w);
    return out;
}

std::string joined(const std::vector<std::string_view>& parts, std::string_view separator) {
    std::string out;
    for (const std::string_view p : parts) {
        if (!out.empty()) out += separator;
        out += p;
    }
    return out;
}

// Опция относится к замеру: строка конструктора видна, а «Кнопки» и
// «Жизни»/«Время» — ещё и та из двух опций строки, что у замера сейчас.
bool spec_applies(const MeasureOptions& o, const OptionSpec& s) {
    if (!option_applies(o, s.row)) return false;
    if (s.key == "buttons") return o.stimulus != Stimulus::Screen;
    if (s.key == "choice") return o.stimulus == Stimulus::Screen;
    if (s.key == "lives") return o.ending == Ending::Lives;
    if (s.key == "duration_s") return o.ending == Ending::Time;
    return true;
}

// Значение опции key в o — словом файла сценария (write_option_lines).
std::string option_word(const MeasureOptions& o, std::string_view key) {
    std::string lines;
    write_option_lines(lines, {}, o, "\n");
    for (const std::string_view line : split_lines(lines)) {
        const std::size_t eq = line.find('=');
        if (eq != std::string_view::npos && line.substr(0, eq) == key)
            return std::string(line.substr(eq + 1));
    }
    return {};
}

Json option_value_json(const MeasureOptions& o, const OptionSpec& s) {
    const std::string word = option_word(o, s.key);
    switch (s.type) {
        case ValueType::Word: return Json::string(word);
        case ValueType::Flag: return Json::boolean(word == "1");
        case ValueType::Number: return Json::number(parse_int(word).value_or(0));
    }
    return {};
}

// Значение модели v для опции s — словом файла; не то — пусто и error.
std::optional<std::string> value_word(const OptionSpec& s, const Json& v, std::string& error) {
    switch (s.type) {
        case ValueType::Word: {
            const std::string* w = v.as_string();
            const std::vector<std::string_view> words = words_of(s);
            if (w == nullptr || std::ranges::find(words, *w) == words.end()) {
                error = std::format("{} must be one of: {}", s.key, joined(words, ", "));
                return std::nullopt;
            }
            return *w;
        }
        case ValueType::Flag: {
            std::optional<bool> b = v.as_bool();
            if (!b && (v.as_int() == 0 || v.as_int() == 1)) b = v.as_int() == 1;
            if (!b) {
                error = std::format("{} must be true or false", s.key);
                return std::nullopt;
            }
            return std::string(*b ? "1" : "0");
        }
        case ValueType::Number: {
            const std::optional<int> n = v.as_int();
            if (!n || *n < s.min || *n > s.max) {
                error = std::format("{} must be an integer {}..{}", s.key, s.min, s.max);
                return std::nullopt;
            }
            return std::to_string(*n);
        }
    }
    return std::nullopt;
}

// Опции объекта options — в o, все или ни одной; ключи — в keys.
bool apply_options(const Json& options, MeasureOptions& o, std::vector<const OptionSpec*>& keys,
                   std::string& error) {
    if (options.kind() != Json::Kind::Object) {
        error = "options must be an object";
        return false;
    }
    MeasureOptions next = o;
    for (const JsonMember& m : options.members()) {
        const OptionSpec* s = find_option(m.key);
        if (s == nullptr) {
            std::vector<std::string_view> known;
            known.reserve(kOptionSpecs.size());
            for (const OptionSpec& k : kOptionSpecs)
                known.push_back(k.key);
            error = std::format("unknown option {}; options: {}", m.key, joined(known, ", "));
            return false;
        }
        const std::optional<std::string> word = value_word(*s, m.value, error);
        if (!word) return false;
        if (!apply_option(s->key, *word, next).value_or(false)) {
            error = std::format("{}: bad value", s->key);
            return false;
        }
        if (std::ranges::find(keys, s) == keys.end()) keys.push_back(s);
    }
    o = next;
    return true;
}

// Опции, которые заданы, но к замеру не относятся, — модели в ответ.
Json not_applied(const MeasureOptions& o, const std::vector<const OptionSpec*>& keys) {
    Json out = Json::array();
    for (const OptionSpec* s : keys)
        if (!spec_applies(o, *s)) out.push(Json::string(std::string(s->key)));
    return out;
}

// Заданные опции для плана: «Размер цели — 30 px; …» на языке игрока.
std::string options_plan(const MeasureOptions& o, const std::vector<const OptionSpec*>& keys) {
    std::string out;
    for (const OptionSpec* s : keys) {
        if (!spec_applies(o, *s)) continue;
        if (!out.empty()) out += "; ";
        out += std::format("{} — {}", option_label(o, s->row), option_value(o, s->row));
    }
    return out;
}

Json stage_json(const Stage& stage, int number) {
    Json out = Json::object();
    out.set("stage", Json::number(number));
    Json& variants = out.set("variants", Json::array());
    for (const MeasureOptions& v : stage.variants)
        variants.push(options_json(v));
    out.set("accuracy", Json::number(stage.pass_accuracy));
    out.set("reaction_ms", Json::number(stage.pass_reaction_ms));
    out.set("hold_pct", Json::number(stage.pass_hold));
    out.set("attempts", Json::number(stage.attempts));
    // «Усложнять» (D-100): опция, края словами файла, ступеней.
    if (const std::optional<AdaptOption> o = stage.adapt.option) {
        Json& adapt = out.set("adaptation", Json::object());
        adapt.set("option", Json::string(std::string(adapt_key(*o))));
        adapt.set("easy", Json::string(adapt_word(*o, stage.adapt.easy)));
        adapt.set("hard", Json::string(adapt_word(*o, stage.adapt.hard)));
        adapt.set("steps", Json::number(stage.adapt.steps));
    }
    return out;
}

Json error_reply(std::string_view error) {
    Json out = Json::object();
    out.set("error", Json::string(std::string(error)));
    return out;
}

Json ok_reply() {
    Json out = Json::object();
    out.set("ok", Json::boolean(true));
    return out;
}

// Номер args[key] — целое 1…count; ключа нет — fallback, а без него —
// ошибка.
std::optional<int> number_arg(const Json& args, std::string_view key, int count, std::string& error,
                              std::optional<int> fallback = std::nullopt) {
    const Json* v = args.find(key);
    if (v == nullptr) {
        if (!fallback) error = std::format("{} is required", key);
        return fallback;
    }
    const std::optional<int> n = v->as_int();
    if (!n || *n < 1 || *n > count) {
        error = std::format("{} must be an integer 1..{}", key, count);
        return std::nullopt;
    }
    return n;
}

int stage_count(const ScenarioDraft& d) {
    return static_cast<int>(d.stages.size());
}

Stage& stage_at(ScenarioDraft& d, int number) {
    return d.stages.at(static_cast<std::size_t>(number - 1));
}

// Ближайшее значение шагом step.
int rounded(int value, int step) {
    return (value + step / 2) / step * step;
}

// ---- Операции: проверка и правка копии; ошибка — текст, копия не в счёт ----

struct Done {
    Json reply;
    std::string plan;
};
struct Outcome {
    std::optional<Done> done;
    std::string error;
};

Outcome done(Json reply, std::string plan = {}) {
    return {.done = Done{.reply = std::move(reply), .plan = std::move(plan)}, .error = {}};
}

Outcome fail(std::string error) {
    return {.done = std::nullopt, .error = std::move(error)};
}

Outcome op_get(const ScenarioDraft& d) {
    return done(scenario_json(d));
}

Outcome op_set_name(ScenarioDraft& d, const Json& args) {
    const std::optional<std::string> name = args.string_at("name");
    if (!name) return fail("name is required");
    const std::string clean = clean_name(*name);
    if (clean.empty()) return fail("name is empty");
    d.name = clean;
    Json reply = ok_reply();
    reply.set("name", Json::string(clean));
    return done(std::move(reply), trf("Имя: {}", clean));
}

Outcome op_set_description(ScenarioDraft& d, const Json& args) {
    const std::optional<std::string> text = args.string_at("description");
    if (!text) return fail("description is required");
    // Пустое — описание из опций, как у сценария без своего (D-102).
    d.description = clean_text(*text, kMaxDescription);
    Json reply = ok_reply();
    reply.set("description", Json::string(d.description));
    return done(std::move(reply), d.description.empty() ? std::string(tr("Описание: из опций"))
                                                        : trf("Описание: {}", d.description));
}

// Опции args["options"] у каждого варианта этапа; заданных нет — ничего.
bool options_to_stage(const Json& args, Stage& stage, std::vector<const OptionSpec*>& keys,
                      std::string& error) {
    const Json* options = args.find("options");
    if (options == nullptr) return true;
    for (MeasureOptions& v : stage.variants)
        if (!apply_options(*options, v, keys, error)) return false;
    return true;
}

Outcome op_add_stage(ScenarioDraft& d, const Json& args) {
    if (stage_count(d) >= kMaxStages) return fail(std::format("at most {} stages", kMaxStages));
    std::string error;
    const std::optional<int> at =
        number_arg(args, "position", stage_count(d) + 1, error, stage_count(d) + 1);
    if (!at) return fail(error);
    Stage stage;
    if (args.find("copy_of") != nullptr) {
        const std::optional<int> from = number_arg(args, "copy_of", stage_count(d), error);
        if (!from) return fail(error);
        stage = stage_at(d, *from);
    }
    std::vector<const OptionSpec*> keys;
    if (!options_to_stage(args, stage, keys, error)) return fail(error);
    d.stages.insert(d.stages.begin() + (*at - 1), stage);
    Json reply = ok_reply();
    reply.set("stage", stage_json(stage, *at));
    reply.set("not_applied", not_applied(stage.variants.front(), keys));
    return done(std::move(reply),
                trf("Новый этап {}: {}", *at, describe_short(stage.variants.front())));
}

Outcome op_remove_stage(ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> n = number_arg(args, "stage", stage_count(d), error);
    if (!n) return fail(error);
    if (stage_count(d) == 1) return fail("the only stage cannot be removed");
    d.stages.erase(d.stages.begin() + (*n - 1));
    Json reply = ok_reply();
    reply.set("stages", Json::number(stage_count(d)));
    return done(std::move(reply), trf("Удалить этап {}", *n));
}

Outcome op_move_stage(ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> from = number_arg(args, "stage", stage_count(d), error);
    if (!from) return fail(error);
    const std::optional<int> to = number_arg(args, "to", stage_count(d), error);
    if (!to) return fail(error);
    if (*from == *to) return done(ok_reply());
    Stage stage = stage_at(d, *from);
    d.stages.erase(d.stages.begin() + (*from - 1));
    d.stages.insert(d.stages.begin() + (*to - 1), std::move(stage));
    return done(ok_reply(), trf("Этап {} — на место {}", *from, *to));
}

Outcome op_add_variant(ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> n = number_arg(args, "stage", stage_count(d), error);
    if (!n) return fail(error);
    Stage& stage = stage_at(d, *n);
    const auto count = static_cast<int>(stage.variants.size());
    if (count >= kMaxVariants) return fail(std::format("at most {} variants", kMaxVariants));
    MeasureOptions variant;
    if (args.find("copy_of") != nullptr) {
        const std::optional<int> from = number_arg(args, "copy_of", count, error);
        if (!from) return fail(error);
        variant = stage.variants.at(static_cast<std::size_t>(*from - 1));
    }
    std::vector<const OptionSpec*> keys;
    if (const Json* options = args.find("options");
        options != nullptr && !apply_options(*options, variant, keys, error))
        return fail(error);
    stage.variants.push_back(variant);
    Json reply = ok_reply();
    reply.set("stage", stage_json(stage, *n));
    reply.set("not_applied", not_applied(variant, keys));
    return done(std::move(reply),
                trf("Этап {}: новый вариант {} — {}", *n, count + 1, describe_short(variant)));
}

Outcome op_remove_variant(ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> n = number_arg(args, "stage", stage_count(d), error);
    if (!n) return fail(error);
    Stage& stage = stage_at(d, *n);
    const std::optional<int> v =
        number_arg(args, "variant", static_cast<int>(stage.variants.size()), error);
    if (!v) return fail(error);
    if (stage.variants.size() == 1) return fail("the only variant of a stage cannot be removed");
    stage.variants.erase(stage.variants.begin() + (*v - 1));
    Json reply = ok_reply();
    reply.set("stage", stage_json(stage, *n));
    return done(std::move(reply), trf("Этап {}: ", *n) + trf("Удалить вариант {}", *v));
}

Outcome op_set_options(ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> n = number_arg(args, "stage", stage_count(d), error);
    if (!n) return fail(error);
    Stage& stage = stage_at(d, *n);
    const Json* options = args.find("options");
    if (options == nullptr) return fail("options is required");
    if (options->kind() == Json::Kind::Object && options->members().empty())
        return fail("options is empty");
    std::vector<const OptionSpec*> keys;
    std::string prefix = trf("Этап {}: ", *n);
    const MeasureOptions* shown = &stage.variants.front();
    if (args.find("variant") != nullptr) {
        const std::optional<int> v =
            number_arg(args, "variant", static_cast<int>(stage.variants.size()), error);
        if (!v) return fail(error);
        MeasureOptions& variant = stage.variants.at(static_cast<std::size_t>(*v - 1));
        if (!apply_options(*options, variant, keys, error)) return fail(error);
        prefix = trf("Этап {} · вариант {}: ", *n, *v);
        shown = &variant;
    } else if (!options_to_stage(args, stage, keys, error)) {
        return fail(error);
    }
    Json reply = ok_reply();
    reply.set("stage", stage_json(stage, *n));
    reply.set("not_applied", not_applied(*shown, keys));
    const std::string changes = options_plan(*shown, keys);
    return done(std::move(reply), changes.empty() ? "" : prefix + changes);
}

// Край правила из параметра модели: слово или число; нет — fallback.
std::optional<int> adapt_end(const Json* v, AdaptOption o, int fallback) {
    if (v == nullptr) return fallback;
    if (const std::string* w = v->as_string()) return parse_adapt_value(o, *w);
    if (const std::optional<int> n = v->as_int()) return parse_adapt_value(o, std::to_string(*n));
    return std::nullopt;
}

// «Усложнять» этапа (D-100): опция, края, ступеней; «none» — снять.
Outcome op_set_adaptation(ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> n = number_arg(args, "stage", stage_count(d), error);
    if (!n) return fail(error);
    Stage& stage = stage_at(d, *n);
    const std::optional<std::string> key = args.string_at("option");
    if (!key) return fail("option is required");
    Json reply = ok_reply();
    if (*key == "none") {
        stage.adapt = {};
        reply.set("stage", stage_json(stage, *n));
        return done(std::move(reply), trf("Этап {}: Усложнять — нет", *n));
    }
    const std::optional<AdaptOption> o = parse_adapt_key(*key);
    if (!o) return fail("option must be none, size, lifetime_ms, targets, lives, range or dash");
    const auto shown = std::ranges::find_if(
        stage.variants, [&](const MeasureOptions& v) { return adapt_applies(*o, v); });
    if (shown == stage.variants.end())
        return fail(std::format("{} does not apply to the variants of this stage", *key));
    Adaptation rule = default_adaptation(*o, *shown);
    const std::optional<int> easy = adapt_end(args.find("easy"), *o, rule.easy);
    const std::optional<int> hard = adapt_end(args.find("hard"), *o, rule.hard);
    if (!easy || !hard) return fail("easy and hard must be values of the option");
    rule.easy = *easy;
    rule.hard = *hard;
    if (const Json* steps = args.find("steps")) {
        const std::optional<int> v = steps->as_int();
        if (!v) return fail("steps must be an integer");
        rule.steps = *v;
    }
    reset_out_of_range(rule);
    if (!rule.active()) return fail("easy and hard must differ");
    stage.adapt = rule;
    // Ступень судится по условию этапа: нет его — условие по умолчанию.
    if (!has_condition(stage)) {
        set_default_condition(stage);
        reply.set("note", Json::string("the stage had no condition: a default one was set"));
    }
    reply.set("stage", stage_json(stage, *n));
    const OptionRow row = adapt_row(*o);
    return done(std::move(reply),
                trf("Этап {}: Усложнять — {}: {} → {}, ступеней {}", *n, option_label(*shown, row),
                    option_value(at_step(*shown, rule, 1), row),
                    option_value(at_step(*shown, rule, rule.steps), row), rule.steps));
}

// Пометка уверенности (D-99): слово модели — слово игроку.
constexpr std::array<std::pair<std::string_view, std::string_view>, 3> kConfidence{{
    {"confirmed", "подтверждено"},
    {"estimated", "оценено"},
    {"unknown", "неизвестно"},
}};

// Опция из кадров записи — с пометкой, насколько она подтверждена: строка
// плана, сценарий не меняется.
Outcome op_mark_confidence(const ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> n = number_arg(args, "stage", stage_count(d), error);
    if (!n) return fail(error);
    const Stage& stage = d.stages.at(static_cast<std::size_t>(*n - 1));
    std::string prefix = trf("Этап {}: ", *n);
    const MeasureOptions* shown = &stage.variants.front();
    if (args.find("variant") != nullptr) {
        const std::optional<int> v =
            number_arg(args, "variant", static_cast<int>(stage.variants.size()), error);
        if (!v) return fail(error);
        shown = &stage.variants.at(static_cast<std::size_t>(*v - 1));
        prefix = trf("Этап {} · вариант {}: ", *n, *v);
    }
    const std::optional<std::string> key = args.string_at("option");
    const OptionSpec* spec = key ? find_option(*key) : nullptr;
    if (spec == nullptr) return fail("option must be an option key");
    if (!spec_applies(*shown, *spec))
        return fail(std::format("{} does not apply to this measurement", spec->key));
    const std::optional<std::string> level = args.string_at("confidence");
    const auto it = std::ranges::find(kConfidence, level.value_or(""),
                                      &std::pair<std::string_view, std::string_view>::first);
    if (it == kConfidence.end()) return fail("confidence must be confirmed, estimated or unknown");
    const std::string note = clean_text(args.string_at("note").value_or(""), kMaxConfidenceNote);
    Json reply = ok_reply();
    reply.set("option", Json::string(std::string(spec->key)));
    reply.set("value", option_value_json(*shown, *spec));
    std::string plan = prefix + std::format("{} — {} · {}", option_label(*shown, spec->row),
                                            option_value(*shown, spec->row), tr(it->second));
    if (!note.empty()) plan += ": " + note;
    return done(std::move(reply), std::move(plan));
}

Outcome op_set_condition(ScenarioDraft& d, const Json& args) {
    std::string error;
    const std::optional<int> n = number_arg(args, "stage", stage_count(d), error);
    if (!n) return fail(error);
    Stage& stage = stage_at(d, *n);
    const Json* accuracy = args.find("accuracy");
    const Json* reaction = args.find("reaction_ms");
    const Json* hold = args.find("hold_pct");
    const Json* attempts = args.find("attempts");
    if (accuracy == nullptr && reaction == nullptr && hold == nullptr && attempts == nullptr)
        return fail("set at least one of accuracy, reaction_ms, hold_pct, attempts");
    std::vector<std::string> parts;
    Json reply = ok_reply();
    if (accuracy != nullptr) {
        const std::optional<int> a = accuracy->as_int();
        if (!a || *a < 0 || *a > kMaxPassAccuracy)
            return fail(std::format("accuracy must be an integer 0..{}", kMaxPassAccuracy));
        stage.pass_accuracy = rounded(*a, kPassAccuracyStep);
        if (stage.pass_accuracy > 0 && !std::ranges::any_of(stage.variants, accuracy_applies))
            reply.set("note", Json::string("accuracy does not apply: all variants use hover"));
        parts.push_back(std::format(
            "{} — {}", tr("Точность не ниже"),
            stage.pass_accuracy > 0 ? trf("{} %", stage.pass_accuracy) : std::string(tr("нет"))));
    }
    if (reaction != nullptr) {
        const std::optional<int> r = reaction->as_int();
        if (!r || (*r != 0 && (*r < kMinPassReactionMs || *r > kMaxPassReactionMs)))
            return fail(std::format("reaction_ms must be 0 or an integer {}..{}",
                                    kMinPassReactionMs, kMaxPassReactionMs));
        stage.pass_reaction_ms = std::clamp(rounded(*r, kPassReactionStepMs),
                                            *r == 0 ? 0 : kMinPassReactionMs, kMaxPassReactionMs);
        if (stage.pass_reaction_ms > 0 && !std::ranges::any_of(stage.variants, reaction_applies))
            reply.set("note", Json::string("reaction does not apply: all variants are strafe"));
        parts.push_back(std::format("{} — {}", tr("Медиана реакции не выше"),
                                    stage.pass_reaction_ms > 0
                                        ? trf("{} мс", stage.pass_reaction_ms)
                                        : std::string(tr("нет"))));
    }
    // Удержание (D-106) — у стрейфа.
    if (hold != nullptr) {
        const std::optional<int> h = hold->as_int();
        if (!h || *h < 0 || *h > kMaxPassHold)
            return fail(std::format("hold_pct must be an integer 0..{}", kMaxPassHold));
        stage.pass_hold = rounded(*h, kPassHoldStep);
        if (stage.pass_hold > 0 && !std::ranges::any_of(stage.variants, hold_applies))
            reply.set("note", Json::string("hold does not apply: no variant is strafe"));
        parts.push_back(std::format(
            "{} — {}", tr("Удержание не ниже"),
            stage.pass_hold > 0 ? trf("{} %", stage.pass_hold) : std::string(tr("нет"))));
    }
    if (attempts != nullptr) {
        const std::optional<int> t = attempts->as_int();
        if (!t || *t < kMinAttempts || *t > kMaxAttempts)
            return fail(
                std::format("attempts must be an integer {}..{}", kMinAttempts, kMaxAttempts));
        stage.attempts = *t;
        parts.push_back(
            std::format("{} — {}", tr("Попыток, если условие не выполнено"), stage.attempts));
    }
    reply.set("stage", stage_json(stage, *n));
    std::string plan = trf("Этап {}: ", *n);
    for (std::size_t i = 0; i < parts.size(); ++i)
        plan += (i > 0 ? "; " : "") + parts[i];
    return done(std::move(reply), std::move(plan));
}

// ---- Схемы параметров для модели ----

Json schema_object() {
    Json out = Json::object();
    out.set("type", Json::string("object"));
    out.set("properties", Json::object());
    return out;
}

Json integer_schema(std::string_view description, int min, int max) {
    Json out = Json::object();
    out.set("type", Json::string("integer"));
    out.set("description", Json::string(std::string(description)));
    out.set("minimum", Json::number(min));
    out.set("maximum", Json::number(max));
    return out;
}

Json options_schema(std::string_view description) {
    Json out = schema_object();
    out.set("description", Json::string(std::string(description)));
    Json& props = out.set("properties", Json::object());
    for (const OptionSpec& s : kOptionSpecs) {
        Json p = Json::object();
        switch (s.type) {
            case ValueType::Word: {
                p.set("type", Json::string("string"));
                Json& values = p.set("enum", Json::array());
                for (const std::string_view w : words_of(s))
                    values.push(Json::string(std::string(w)));
                break;
            }
            case ValueType::Flag: p.set("type", Json::string("boolean")); break;
            case ValueType::Number:
                p.set("type", Json::string("integer"));
                p.set("minimum", Json::number(s.min));
                p.set("maximum", Json::number(s.max));
                break;
        }
        p.set("description", Json::string(std::string(s.about)));
        props.set(std::string(s.key), std::move(p));
    }
    out.set("additionalProperties", Json::boolean(false));
    return out;
}

using Prop = std::pair<std::string, Json>;

Prop prop(std::string_view key, Json schema) {
    return {std::string(key), std::move(schema)};
}

template <class... P>
std::vector<Prop> props_of(P&&... p) {
    std::vector<Prop> out;
    (out.push_back(std::forward<P>(p)), ...);
    return out;
}

// Схема с параметрами props и обязательными required.
Json params(std::vector<Prop> props, const std::vector<std::string_view>& required) {
    Json out = schema_object();
    Json& p = out.set("properties", Json::object());
    for (auto& [key, schema] : props)
        p.set(key, std::move(schema));
    if (!required.empty()) {
        Json& r = out.set("required", Json::array());
        for (const std::string_view key : required)
            r.push(Json::string(std::string(key)));
    }
    out.set("additionalProperties", Json::boolean(false));
    return out;
}

Prop stage_prop(std::string_view description) {
    return prop("stage", integer_schema(description, 1, kMaxStages));
}

}  // namespace

Json options_json(const MeasureOptions& options) {
    Json out = Json::object();
    for (const OptionSpec& s : kOptionSpecs)
        if (spec_applies(options, s)) out.set(std::string(s.key), option_value_json(options, s));
    return out;
}

Json scenario_json(const ScenarioDraft& draft) {
    Json out = Json::object();
    out.set("name", Json::string(draft.name));
    out.set("description", Json::string(draft.description));
    Json& stages = out.set("stages", Json::array());
    for (std::size_t i = 0; i < draft.stages.size(); ++i)
        stages.push(stage_json(draft.stages[i], static_cast<int>(i) + 1));
    return out;
}

std::vector<OperationSpec> scenario_operations() {
    std::vector<OperationSpec> out;
    const auto add = [&](std::string_view name, std::string_view description, Json parameters) {
        out.push_back(
            {.name = name, .description = description, .parameters = std::move(parameters)});
    };
    add("get_scenario", "Return the current scenario: name, stages with variants and conditions.",
        params({}, {}));
    Json name = Json::object();
    name.set("type", Json::string("string"));
    name.set("description", Json::string(std::format("up to {} characters", kMaxScenarioName)));
    add("set_name", "Rename the scenario.",
        params(props_of(prop("name", std::move(name))), {"name"}));
    Json text = Json::object();
    text.set("type", Json::string("string"));
    text.set("description", Json::string(std::format("up to {} characters; empty - the player "
                                                     "sees a description built from the options",
                                                     kMaxDescription)));
    add("set_description",
        "Set the scenario description the player reads in the menu and on the scenario page: "
        "what it trains and how, in one or two sentences.",
        params(props_of(prop("description", std::move(text))), {"description"}));
    add("add_stage",
        "Insert a stage. Without copy_of the stage has one variant with default options; "
        "options then apply to every variant of the new stage.",
        params(props_of(prop("position",
                             integer_schema("1-based place; default - at the end", 1, kMaxStages)),
                        prop("copy_of", integer_schema("copy this stage with its variants and "
                                                       "condition",
                                                       1, kMaxStages)),
                        prop("options", options_schema("options to set"))),
               {}));
    add("remove_stage", "Remove a stage; the only stage cannot be removed.",
        params(props_of(stage_prop("stage to remove")), {"stage"}));
    add("move_stage", "Move a stage to another place.",
        params(props_of(stage_prop("stage to move"),
                        prop("to", integer_schema("new 1-based place", 1, kMaxStages))),
               {"stage", "to"}));
    add("add_variant",
        "Add a variant at the end of a stage: default options, or a copy of copy_of; then "
        "options.",
        params(props_of(stage_prop("stage"),
                        prop("copy_of",
                             integer_schema("copy this variant of the stage", 1, kMaxVariants)),
                        prop("options", options_schema("options to set"))),
               {"stage"}));
    add("remove_variant", "Remove a variant; the only variant of a stage cannot be removed.",
        params(props_of(stage_prop("stage"),
                        prop("variant", integer_schema("variant to remove", 1, kMaxVariants))),
               {"stage", "variant"}));
    add("set_options",
        "Set options of one variant, or of every variant of the stage when variant is omitted. "
        "Options that do not apply to the measurement are kept but have no effect; the reply "
        "lists them in not_applied.",
        params(props_of(stage_prop("stage"),
                        prop("variant", integer_schema("variant; omit for all", 1, kMaxVariants)),
                        prop("options", options_schema("options to set"))),
               {"stage", "options"}));
    add("set_condition",
        "Set the transition condition of a stage. Values are rounded to the step: accuracy and "
        "hold - 5 %, reaction - 10 ms. Accuracy and reaction do not apply to strafe, hold "
        "applies only to strafe.",
        params(props_of(stage_prop("stage"),
                        prop("accuracy", integer_schema("accuracy at least, %; 0 - no condition", 0,
                                                        kMaxPassAccuracy)),
                        prop("reaction_ms", integer_schema("median net reaction at most, ms; 0 - "
                                                           "no condition, else 100..1000",
                                                           0, kMaxPassReactionMs)),
                        prop("hold_pct", integer_schema("aim hold on a strafing enemy at least, "
                                                        "%; 0 - no condition",
                                                        0, kMaxPassHold)),
                        prop("attempts", integer_schema("tries before the scenario ends",
                                                        kMinAttempts, kMaxAttempts))),
               {"stage"}));
    Json option = Json::object();
    option.set("type", Json::string("string"));
    option.set("description", Json::string("option to make harder; none - remove the rule"));
    Json& adapt_keys = option.set("enum", Json::array());
    adapt_keys.push(Json::string("none"));
    for (int i = 0; i < kAdaptOptions; ++i)
        adapt_keys.push(Json::string(std::string(adapt_key(static_cast<AdaptOption>(i)))));
    const auto end_schema = [](std::string_view description) {
        Json schema = Json::object();
        schema.set("type", Json::string("string"));
        schema.set("description", Json::string(std::string(description)));
        return schema;
    };
    add("set_adaptation",
        "Set the adaptation rule of a stage (or remove it with option none): one option goes "
        "from an easy to a hard value in 2-10 steps. The program plays the stage at the player's "
        "step and moves it between runs: two successes in a row (the stage condition met) - "
        "harder, a failure - easier. A stage without a condition gets a default one.",
        params(props_of(stage_prop("stage"), prop("option", std::move(option)),
                        prop("easy", end_schema("value of the easiest step, as in set_options "
                                                "(number or word); default - the variant's")),
                        prop("hard", end_schema("value of the hardest step; default - the "
                                                "option's hardest")),
                        prop("steps",
                             integer_schema("number of steps", kMinAdaptSteps, kMaxAdaptSteps))),
               {"stage", "option"}));
    Json level = Json::object();
    level.set("type", Json::string("string"));
    level.set("description",
              Json::string("confirmed - the frames show it; estimated - inferred from the "
                           "frames; unknown - the frames do not show it, the value is a default"));
    Json& levels = level.set("enum", Json::array());
    for (const auto& [word, label] : kConfidence)
        levels.push(Json::string(std::string(word)));
    Json key = Json::object();
    key.set("type", Json::string("string"));
    key.set("description", Json::string("option key, as in set_options"));
    Json& keys = key.set("enum", Json::array());
    for (const OptionSpec& spec : kOptionSpecs)
        keys.push(Json::string(std::string(spec.key)));
    Json note = Json::object();
    note.set("type", Json::string("string"));
    note.set("description",
             Json::string(std::format("why, briefly, in the language of the request; up to {} "
                                      "characters",
                                      kMaxConfidenceNote)));
    add("mark_confidence",
        "Mark how well the frames of a recording support the current value of an option of one "
        "variant (or of the first variant when variant is omitted). Changes nothing; the player "
        "sees the mark next to the value in the plan. Call it after setting the option.",
        params(props_of(
                   stage_prop("stage"),
                   prop("variant", integer_schema("variant; omit for the first", 1, kMaxVariants)),
                   prop("option", std::move(key)), prop("confidence", std::move(level)),
                   prop("note", std::move(note))),
               {"stage", "option", "confidence"}));
    return out;
}

std::string scenario_instructions() {
    std::string out = std::format(
        "You edit a scenario of DP AIM Trainer, a reaction time trainer and warm-up for "
        "shooters, at the player's request. Change it only with the tools: each call is "
        "checked, and an error says what to fix. The player sees the list of your changes "
        "and applies or discards them.\n\n"
        "A scenario has a name, a description for the player and 1-{} stages played in "
        "order. A stage has 1-{} variants "
        "- "
        "measurement options; each time the stage starts, one variant is picked at random. "
        "A "
        "stage may have a transition condition: accuracy at least A % (0 - none; hover has "
        "no "
        "accuracy) and median net reaction at most R ms (0 - none, else {}-{}). If the "
        "condition is not met, the stage is played again; after attempts tries ({}-{}) the "
        "scenario ends. Stages and variants are numbered from 1.\n\n"
        "Options of a variant (the scenario shows only those that apply to the "
        "measurement):\n",
        kMaxStages, kMaxVariants, kMinPassReactionMs, kMaxPassReactionMs, kMinAttempts,
        kMaxAttempts);
    for (const OptionSpec& s : kOptionSpecs) {
        std::string values;
        switch (s.type) {
            case ValueType::Word: values = joined(words_of(s), " | "); break;
            case ValueType::Flag: values = "true | false"; break;
            case ValueType::Number: values = std::format("integer {}..{}", s.min, s.max); break;
        }
        out += std::format("- {}: {} - {}\n", s.key, values, s.about);
    }
    out +=
        "\nWhen you build a scenario or change what it trains, also write its description "
        "with set_description in the language of the request.\n"
        "\nReply to the player briefly in the language of the request: what you changed and "
        "why. If the request cannot be done with these options, say so and change nothing.";
    return out;
}

std::string video_instructions() {
    return "\n\nThe player attached frames of a short clip of a real game, evenly spaced over "
           "the clip; each frame is labeled with its time from the clip start. Build or adjust "
           "the scenario so that it trains the reaction the clip shows. The first supported "
           "category is an enemy peeking from cover: use stimulus peek; arena by the cover "
           "(doorway - one opening, doors - two, yard - boxes in the open); range by the "
           "enemy's apparent distance; dash by how the enemy comes out (none - steps out, walk, "
           "run or knife - crosses the opening); moving if the enemy keeps moving while "
           "visible; lifetime_ms by how long the enemy stays visible; targets by enemies "
           "visible at once; prefire if the exit point is predictable; cue if steps or a "
           "shadow give the peek away. Times come from the frame labels and are accurate only "
           "to the step between frames. Use only what the frames show: an option the frames do "
           "not support stays as it is. Mark every option you set from the clip with "
           "mark_confidence: confirmed, estimated or unknown, with a short reason. "
           "If the clip is not a peek from cover, say what it shows and change nothing. End "
           "the reply with what is missing in the frames to set the options more precisely "
           "(for example the moment the enemy appears, or a frame closer to it).";
}

OperationResult apply_operation(ScenarioDraft& draft, std::string_view name, const Json& args) {
    OperationResult result;
    if (args.kind() != Json::Kind::Object && !args.is_null()) {
        result.reply = error_reply("arguments must be an object");
        return result;
    }
    ScenarioDraft next = draft;
    Outcome outcome;
    if (name == "get_scenario")
        outcome = op_get(draft);
    else if (name == "set_name")
        outcome = op_set_name(next, args);
    else if (name == "set_description")
        outcome = op_set_description(next, args);
    else if (name == "add_stage")
        outcome = op_add_stage(next, args);
    else if (name == "remove_stage")
        outcome = op_remove_stage(next, args);
    else if (name == "move_stage")
        outcome = op_move_stage(next, args);
    else if (name == "add_variant")
        outcome = op_add_variant(next, args);
    else if (name == "remove_variant")
        outcome = op_remove_variant(next, args);
    else if (name == "set_options")
        outcome = op_set_options(next, args);
    else if (name == "set_condition")
        outcome = op_set_condition(next, args);
    else if (name == "set_adaptation")
        outcome = op_set_adaptation(next, args);
    else if (name == "mark_confidence")
        outcome = op_mark_confidence(draft, args);
    else
        outcome = fail(std::format("unknown operation {}", name));
    if (!outcome.done) {
        result.reply = error_reply(outcome.error);
        return result;
    }
    result.ok = true;
    result.reply = std::move(outcome.done->reply);
    result.plan = std::move(outcome.done->plan);
    draft = std::move(next);
    return result;
}

OperationResult ScenarioEdit::apply(std::string_view name, const Json& args) {
    OperationResult result = apply_operation(draft_, name, args);
    if (!result.plan.empty()) plan_.push_back(result.plan);
    return result;
}

void ScenarioVersions::push(ScenarioDraft before) {
    versions_.push_back(std::move(before));
    if (std::cmp_greater(versions_.size(), kMaxVersions)) versions_.erase(versions_.begin());
}

std::optional<ScenarioDraft> ScenarioVersions::undo() {
    if (versions_.empty()) return std::nullopt;
    ScenarioDraft last = std::move(versions_.back());
    versions_.pop_back();
    return last;
}

}  // namespace aim::core
