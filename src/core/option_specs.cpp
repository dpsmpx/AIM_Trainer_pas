#include "core/option_specs.h"

#include <algorithm>

#include "core/text.h"

namespace aim::core {

namespace {

// Порядок — как строки конструктора (OptionRow).
constexpr std::array kOptionSpecs{
    OptionSpec{.key = "stimulus",
               .row = OptionRow::Stimulus,
               .type = OptionType::Word,
               .words = {"target", "screen", "peek", "sound"},
               .about = "what the player reacts to: target - targets on the field; screen - the "
                        "whole window changes color after a random pause; peek - an enemy comes "
                        "out from cover in a 3D scene (aim with the mouse as in CS2, shoot with "
                        "the left button); sound - a tone after a random pause"},
    OptionSpec{.key = "arena",
               .row = OptionRow::Arena,
               .type = OptionType::Word,
               .words = {"doorway", "yard", "doors", "ring", "facade"},
               .about = "3D scene: doorway - a wall with a doorway, the enemy peeks out of it; "
                        "yard - a yard with boxes at 5-50 m; doors - a wall with two doorways; "
                        "ring - eight boxes around the player, the enemy comes out to the side "
                        "or behind, out of view, and his steps are heard first (no prefire, no "
                        "cue); facade - a three-storey building 12 m ahead, the enemy peeks out of "
                        "a window on any floor"},
    OptionSpec{.key = "range",
               .row = OptionRow::Range,
               .type = OptionType::Word,
               .words = {"any", "near", "mid", "far"},
               .about = "yard: enemy distance - any, near 5-15 m, mid 15-30 m, far 30-50 m"},
    OptionSpec{.key = "dash",
               .row = OptionRow::Dash,
               .type = OptionType::Word,
               .words = {"none", "walk", "run", "knife"},
               .about = "yard: none - the enemy steps out from a box; walk, run, knife - runs "
                        "from box to box at 3, 5.5 or 6.4 m/s"},
    OptionSpec{.key = "wave",
               .row = OptionRow::Dash,
               .type = OptionType::Flag,
               .about = "yard without dash: all enemies (targets) come out at once from "
                        "different boxes; the measure is time per enemy - from the wave showing, "
                        "then from the previous hit; no prefire or cue"},
    OptionSpec{.key = "strafe",
               .row = OptionRow::Dash,
               .type = OptionType::Word,
               .words = {"none", "walk", "run"},
               .about = "yard without dash or wave: walk (2.5 m/s) or run (5 m/s) - one enemy "
                        "comes out and strafes left and right, reversing every 0.3-1 s; no "
                        "shooting: the measure is the share of time the crosshair stays on him "
                        "(higher is better) and the median time to get back on him after a "
                        "reversal; under 50 % counts as a missed enemy"},
    OptionSpec{.key = "action",
               .row = OptionRow::Action,
               .type = OptionType::Word,
               .words = {"click", "hover"},
               .about = "how a target is taken: click, or hover - keep the cursor on it (no "
                        "buttons, no bombs, no accuracy)"},
    OptionSpec{.key = "buttons",
               .row = OptionRow::Buttons,
               .type = OptionType::Word,
               .words = {"left", "color", "color4"},
               .about = "click targets: left - left button only; color - blue by left, red by "
                        "right; color4 - also green by mouse button 4, yellow by button 5"},
    OptionSpec{.key = "choice",
               .row = OptionRow::Buttons,
               .type = OptionType::Word,
               .words = {"left", "color", "color4"},
               .about = "screen: left - any button; color, color4 - the button by the signal "
                        "color, as with targets"},
    OptionSpec{.key = "moving",
               .row = OptionRow::Moving,
               .type = OptionType::Flag,
               .about = "targets move and bounce off the edges; in 3D the enemy moves"},
    OptionSpec{.key = "appear",
               .row = OptionRow::Appear,
               .type = OptionType::Word,
               .words = {"grow", "full"},
               .about = "grow - a target grows and shrinks; full - appears at full size"},
    OptionSpec{.key = "bombs",
               .row = OptionRow::Bombs,
               .type = OptionType::Flag,
               .about = "bombs (white cross) among targets: a click on one ends the measurement"},
    OptionSpec{.key = "size",
               .row = OptionRow::Size,
               .type = OptionType::Number,
               .min = kMinTargetSize,
               .max = kMaxTargetSize,
               .about = "peak target radius, px"},
    OptionSpec{.key = "lifetime_ms",
               .row = OptionRow::Lifetime,
               .type = OptionType::Number,
               .min = kMinLifetimeMs,
               .max = kMaxLifetimeMs,
               .about = "target lifetime, ms; in 3D - how long the enemy stays visible"},
    OptionSpec{.key = "targets",
               .row = OptionRow::Targets,
               .type = OptionType::Number,
               .min = kMinTargets,
               .max = kMaxTargets,
               .about = "targets on the field at once; in 3D - enemies at once, at most 3"},
    OptionSpec{.key = "walking",
               .row = OptionRow::Walking,
               .type = OptionType::Flag,
               .about = "3D: the player can walk with WASD"},
    OptionSpec{.key = "prefire",
               .row = OptionRow::Prefire,
               .type = OptionType::Flag,
               .about = "3D: the exit point is known in advance and marked at the cover edge"},
    OptionSpec{.key = "catch",
               .row = OptionRow::Catch,
               .type = OptionType::Flag,
               .about = "screen: catch trials - some trials have no signal, a click is an error"},
    OptionSpec{.key = "cue",
               .row = OptionRow::Cue,
               .type = OptionType::Flag,
               .about = "screen: a frame 0.5-1 s before the signal, some frames are false; 3D: "
                        "shadow and steps before the enemy comes out, 20 % are false"},
    OptionSpec{.key = "ending",
               .row = OptionRow::Ending,
               .type = OptionType::Word,
               .words = {"lives", "time"},
               .about = "the measurement ends when lives run out (each error costs one) or when "
                        "time is up"},
    OptionSpec{.key = "lives",
               .row = OptionRow::Amount,
               .type = OptionType::Number,
               .min = kMinLives,
               .max = kMaxLives,
               .about = "lives, when ending is lives"},
    OptionSpec{.key = "duration_s",
               .row = OptionRow::Amount,
               .type = OptionType::Number,
               .min = kMinDurationS,
               .max = kMaxDurationS,
               .about = "duration, s, when ending is time"},
    OptionSpec{.key = "speedup",
               .row = OptionRow::Speedup,
               .type = OptionType::Flag,
               .about = "targets live shorter every 10 hits; only when ending is lives"},
};


}  // namespace

std::span<const OptionSpec> option_specs() {
    return kOptionSpecs;
}

const OptionSpec* find_option_spec(std::string_view key) {
    const auto it = std::ranges::find(kOptionSpecs, key, &OptionSpec::key);
    return it == kOptionSpecs.end() ? nullptr : &*it;
}

std::vector<std::string_view> spec_words(const OptionSpec& s) {
    std::vector<std::string_view> out;
    for (const std::string_view w : s.words)
        if (!w.empty()) out.push_back(w);
    return out;
}

bool spec_applies(const MeasureOptions& o, const OptionSpec& s) {
    if (!option_applies(o, s.row)) return false;
    if (s.key == "buttons") return o.stimulus != Stimulus::Screen;
    if (s.key == "choice") return o.stimulus == Stimulus::Screen;
    if (s.key == "lives") return o.ending == Ending::Lives;
    if (s.key == "duration_s") return o.ending == Ending::Time;
    return true;
}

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
        case OptionType::Word: return Json::string(word);
        case OptionType::Flag: return Json::boolean(word == "1");
        case OptionType::Number: return Json::number(parse_int(word).value_or(0));
    }
    return {};
}

}  // namespace aim::core
