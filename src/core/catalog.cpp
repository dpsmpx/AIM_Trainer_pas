#include "core/catalog.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <utility>

#include "core/adaptive.h"
#include "core/lang.h"

namespace aim::core {

namespace {

// Слова записей в профиле: встроенные — по порядку kPresets (номер «Своего
// набора» сдвинулся, когда появилось «Выглядывание», D-58), за ними —
// программы (D-105).
constexpr std::array<std::string_view, kCatalogSize> kWords{
    "color",    "classic", "dual",       "tracking",   "flick",     "peek",     "range",
    "sound",    "doors",   "prefire",    "dash",       "wave",      "flank",    "strafe",
    "vertical", "warmup5", "flick_ramp", "track_ramp", "two_hands", "warmup3d", "pure_reaction"};

// Меток у записи каталога — не больше; пустая — нет метки.
constexpr std::size_t kEntryTags = 2;
using Tags = std::array<std::string_view, kEntryTags>;

// Метки встроенных — по порядку kPresets.
constexpr std::array<Tags, kPresetCount> kPresetTags{{
    {"реакция"},
    {"2D"},
    {"2D", "кнопки"},
    {"2D", "слежение"},
    {"2D", "флик"},
    {"3D"},
    {"3D"},
    {"реакция"},
    {"3D"},
    {"3D"},
    {"3D"},
    {"3D", "переключение"},
    {"3D", "звук"},
    {"3D", "слежение"},
    {"3D"},
}};

// Программа (D-105): имя, описание, сложность, метки.
struct Program {
    std::string_view name;
    std::string_view description;
    Difficulty difficulty = Difficulty::None;
    Tags tags;
};

constexpr std::array<Program, kProgramCount> kPrograms{{
    {.name = "Разминка 5 минут",
     .description = "Пять минут перед игрой: смена цвета, щелчки, флики и слежение — по минуте.",
     .difficulty = Difficulty::Easy,
     .tags = {"разминка"}},
    {.name = "Флики с усложнением",
     .description =
         "Флик с условием точности 80 %: два успеха подряд — цель живёт меньше, до 300 мс.",
     .difficulty = Difficulty::Hard,
     .tags = {"флик", "усложнение"}},
    {.name = "Слежение с усложнением",
     .description = "Слежение: два успеха подряд — цель меньше, до самой маленькой.",
     .difficulty = Difficulty::Medium,
     .tags = {"слежение", "усложнение"}},
    {.name = "Две руки",
     .description = "Минута двумя кнопками по цвету, затем минута четырьмя.",
     .difficulty = Difficulty::Medium,
     .tags = {"кнопки", "разминка"}},
    {.name = "3D-разминка",
     .description = "3D: выглядывание, дальность и перебежка — по минуте.",
     .difficulty = Difficulty::Medium,
     .tags = {"3D", "разминка"}},
    {.name = "Чистая реакция",
     .description = "Смена цвета с пустыми пробами, затем тон — реакция без поиска цели.",
     .difficulty = Difficulty::Easy,
     .tags = {"реакция"}},
}};

const Program& program(int i) {
    return kPrograms.at(static_cast<std::size_t>(i - kPresetCount));
}

bool is_program(int i) {
    return i >= kPresetCount && i < kCatalogSize;
}

// Этап программы без условия — встроенный набор preset по времени.
Stage timed(MeasureOptions o) {
    o.ending = Ending::Time;
    o.duration_s = kProgramStageS;
    return stage_of(normalized(o));
}

// Этапы программы i.
std::vector<Stage> program_stages(int i, const PresetSettings& settings) {
    const auto preset = [&](int p) { return preset_options(p, settings); };
    switch (i - kPresetCount) {
        case 0: return {timed(preset(0)), timed(preset(1)), timed(preset(4)), timed(preset(3))};
        case 1: {
            // Флик: точность не ниже 80 %, жизнь цели 700 → 300 мс, 5 ступеней.
            Stage s = stage_of(preset(4));
            s.pass_accuracy = kAdaptAccuracy;
            s.adapt = {.option = AdaptOption::Lifetime,
                       .easy = 700,
                       .hard = kMinLifetimeMs,
                       .steps = kDefaultAdaptSteps};
            (void)reset_out_of_range(s.adapt);
            return {s};
        }
        case 2: {
            // Слежение: размер от нынешнего до самого маленького, условие —
            // по умолчанию «Усложнять» (D-100).
            Stage s = stage_of(preset(3));
            set_adaptation(s, AdaptOption::Size, s.variants.front());
            return {s};
        }
        case 3: {
            MeasureOptions four = preset(2);
            four.buttons = Buttons::Four;
            return {timed(preset(2)), timed(four)};
        }
        case 4: return {timed(preset(5)), timed(preset(6)), timed(preset(10))};
        case 5: {
            MeasureOptions pure = preset(0);
            pure.catch_trials = true;
            return {timed(pure), timed(preset(7))};
        }
        default: break;
    }
    return {stage_of(preset(1))};
}

}  // namespace

std::string_view catalog_name(int i) {
    if (is_program(i)) return program(i).name;
    return kPresets.at(static_cast<std::size_t>(std::clamp(i, 0, kPresetCount - 1))).name;
}

std::string_view catalog_word(int i) {
    return kWords.at(static_cast<std::size_t>(std::clamp(i, 0, kCatalogSize - 1)));
}

std::optional<int> parse_catalog_word(std::string_view word) {
    for (std::size_t i = 0; i < kWords.size(); ++i)
        if (kWords.at(i) == word) return static_cast<int>(i);
    return std::nullopt;
}

std::string catalog_description(int i) {
    if (is_program(i)) return std::string(tr(program(i).description));
    return std::string(
        tr(kPresets.at(static_cast<std::size_t>(std::clamp(i, 0, kPresetCount - 1))).description));
}

Difficulty catalog_difficulty(int i) {
    return is_program(i) ? program(i).difficulty : builtin_difficulty(i);
}

std::vector<std::string> catalog_tags(int i) {
    const Tags& words =
        is_program(i)
            ? program(i).tags
            : kPresetTags.at(static_cast<std::size_t>(std::clamp(i, 0, kPresetCount - 1)));
    std::vector<std::string> out;
    for (const std::string_view w : words)
        if (!w.empty()) out.emplace_back(tr(w));
    return out;
}

Scenario catalog_scenario(int i, const PresetSettings& settings) {
    Scenario s = builtin_scenario(std::clamp(i, 0, kPresetCount - 1), settings);
    if (is_program(i)) {
        s.name = std::string(catalog_name(i));
        s.stages = program_stages(i, settings);
        s.builtin = i;
        // Описание программы — текстом игрока на языке интерфейса (D-102).
        s.about.description = catalog_description(i);
    }
    s.about.difficulty = catalog_difficulty(i);
    s.about.tags = catalog_tags(i);
    return s;
}

std::vector<std::string> stages_in_words(const Scenario& s) {
    std::vector<std::string> lines;
    for (std::size_t n = 0; n < s.stages.size(); ++n) {
        const Stage& stage = s.stages[n];
        // Виды вариантов без повтора: «Классика / Флик».
        std::string kinds;
        std::vector<int> seen;
        for (const MeasureOptions& v : stage.variants) {
            const int kind = preset_like(v);
            if (std::ranges::find(seen, kind) != seen.end()) continue;
            if (!seen.empty()) kinds += " / ";
            kinds += tr(kPresets.at(static_cast<std::size_t>(kind)).name);
            seen.push_back(kind);
        }
        const MeasureOptions& o = stage.variants.front();
        std::string line = std::format("{}. {} · ", n + 1, kinds);
        line += o.ending == Ending::Lives ? trf("{} жизней", o.lives) : trf("{} с", o.duration_s);
        if (stage.pass_accuracy > 0) line += trf(" · точность от {} %", stage.pass_accuracy);
        if (stage.pass_reaction_ms > 0) line += trf(" · медиана до {} мс", stage.pass_reaction_ms);
        if (stage.pass_hold > 0) line += trf(" · удержание от {} %", stage.pass_hold);
        if (stage.adapt.active())
            line += trf(" · усложнять «{}»: {} → {}", stage_value(stage, o, StageRow::Adapt),
                        stage_value(stage, o, StageRow::AdaptEasy),
                        stage_value(stage, o, StageRow::AdaptHard));
        lines.push_back(std::move(line));
    }
    return lines;
}

MeasureOptions first_stage_preview(const Scenario& s) {
    const Stage& first = s.stages.front();
    const MeasureOptions& o = first.variants.front();
    return first.adapt.active() ? at_step(o, first.adapt, 1) : o;
}

bool catalog_in_list(const std::vector<Scenario>& list, int i) {
    return std::ranges::any_of(list, [i](const Scenario& s) { return s.builtin == i; });
}

bool add_from_catalog(std::vector<Scenario>& list, int i, bool copy) {
    if (i < 0 || i >= kCatalogSize || static_cast<int>(list.size()) >= kMaxScenarios) return false;
    if (!copy && catalog_in_list(list, i)) return false;
    Scenario s = catalog_scenario(i);
    if (copy) {
        // Копия — свой сценарий: имя без повтора, не встроенный.
        s.name = unique_name(list, tr(s.name));
        s.builtin.reset();
    }
    list.push_back(std::move(s));
    number_scenarios(list);
    return true;
}

}  // namespace aim::core
