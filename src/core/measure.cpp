#include "core/measure.h"

#include <algorithm>
#include <cmath>
#include <format>

#include "core/lang.h"
#include "core/rules.h"
#include "core/text.h"

namespace aim::core {

namespace {

// Сцена для игрока.
std::string_view arena_text(Arena a) {
    switch (a) {
        case Arena::Yard: return "площадка с ящиками";
        case Arena::Doors: return "два прохода";
        case Arena::Ring: return "круг";
        case Arena::Facade: return "здание";
        case Arena::Doorway: break;
    }
    return "проход";
}

// Перебежка для игрока.
std::string_view dash_text(Dash d) {
    switch (d) {
        case Dash::Walk: return "шагом";
        case Dash::Run: return "бегом";
        case Dash::Knife: return "с ножом";
        case Dash::None: break;
    }
    return "нет";
}

// Стрейф для игрока (D-103).
std::string_view strafe_text(Strafe s) {
    return s == Strafe::Walk ? "шагом" : "бегом";
}

// Противник на площадке для игрока — строка «Противник» конструктора:
// выходит, волной, стрейфом (D-103) или перебегает (D-66).
std::string_view yard_text(const MeasureOptions& o) {
    switch (o.strafe) {
        case Strafe::Walk: return "стрейф шагом";
        case Strafe::Run: return "стрейф бегом";
        case Strafe::None: break;
    }
    switch (o.dash) {
        case Dash::Walk: return "перебегает шагом";
        case Dash::Run: return "перебегает бегом";
        case Dash::Knife: return "перебегает с ножом";
        case Dash::None: break;
    }
    return o.wave ? "волной" : "выходит";
}

// Дальность для игрока.
std::string_view range_text(Range r) {
    switch (r) {
        case Range::Near: return "близко";
        case Range::Mid: return "средне";
        case Range::Far: return "далеко";
        case Range::Any: break;
    }
    return "любая";
}

}  // namespace

const std::array<Preset, kPresetCount> kPresets{{
    {"Реакция на цвет",
     "Окно меняет цвет через случайную паузу — щёлкни как можно быстрее. Щелчок раньше — "
     "фальстарт.",
     {.stimulus = Stimulus::Screen, .ending = Ending::Time},
     1.0},
    {"Классика",
     "Щёлкай ЛКМ по появляющимся кругам. Чем ближе к центру — тем выше точность.",
     {},
     1.0},
    {"Две кнопки",
     "Синие круги — ЛКМ, красные — ПКМ. Проверь обе руки.",
     {.buttons = Buttons::Two},
     1.0},
    {"Слежение",
     "Удерживай курсор на движущемся круге, пока он не засчитается.",
     {.action = Action::Hover, .moving = true, .grows = false, .bombs = false},
     2.5},
    {"Флик",
     "Круг сразу полного размера и живёт недолго. Тренируй резкий перенос прицела.",
     {.grows = false},
     0.7},
    {"Выглядывание",
     "3D: противник выглядывает из-за угла. Взгляд — мышью, как в CS2; WASD — шаг; выстрел — "
     "ЛКМ.",
     {.stimulus = Stimulus::Peek, .bombs = false},
     1.0},
    {"Дальность",
     "3D: противник выходит из-за ящика в 5–50 м. Взгляд — мышью, WASD — шаг, выстрел — ЛКМ.",
     {.stimulus = Stimulus::Peek, .bombs = false, .arena = Arena::Yard},
     1.0},
    {"Реакция на звук",
     "Через случайную паузу звучит тон — щёлкни как можно быстрее. Щелчок раньше — фальстарт.",
     {.stimulus = Stimulus::Sound, .ending = Ending::Time},
     1.0},
    {"Два прохода",
     "3D: стена с двумя проходами — противник выходит из любого. Взгляд — мышью, WASD — шаг, "
     "выстрел — ЛКМ.",
     {.stimulus = Stimulus::Peek, .bombs = false, .arena = Arena::Doors},
     1.0},
    {"Префайр",
     "3D: метка на краю прохода — оттуда выйдет противник. Наведись заранее: в итоге — реакция и "
     "угол наводки.",
     {.stimulus = Stimulus::Peek, .bombs = false, .prefire = true},
     1.0},
    {"Перебежка",
     "3D: противник перебегает от ящика к ящику, не останавливаясь. Успей взять его на открытом "
     "месте.",
     {.stimulus = Stimulus::Peek, .bombs = false, .arena = Arena::Yard, .dash = Dash::Run},
     1.0},
    {"Волна",
     "3D: противники выходят разом из-за разных ящиков. Снимай всех: мера — время на "
     "противника.",
     {.stimulus = Stimulus::Peek,
      .bombs = false,
      .targets = 3,
      .arena = Arena::Yard,
      .range = Range::Mid,
      .wave = true},
     2.5},
    {"Сбоку и сзади",
     "3D: противник выходит сбоку или сзади, вне поля зрения; шаги — с его стороны. "
     "Развернись и стреляй: реакция — с разворотом.",
     {.stimulus = Stimulus::Peek, .bombs = false, .arena = Arena::Ring},
     2.0},
    {"Стрейф",
     "3D: противник выбегает из-за ящика и бегает вправо-влево. Держи прицел на нём: мера — "
     "доля удержания.",
     {.stimulus = Stimulus::Peek,
      .bombs = false,
      .arena = Arena::Yard,
      .range = Range::Near,
      .strafe = Strafe::Run},
     3.0},
    {"Вертикаль",
     "3D: противник выглядывает из окна здания — на любом из трёх этажей. Наводи по высоте.",
     {.stimulus = Stimulus::Peek, .bombs = false, .arena = Arena::Facade},
     1.5},
}};

MeasureOptions normalized(const MeasureOptions& options) {
    MeasureOptions o = options;
    const MeasureOptions defaults;
    o.target_size = std::clamp(o.target_size, kMinTargetSize, kMaxTargetSize);
    o.lifetime_ms = std::clamp(o.lifetime_ms, kMinLifetimeMs, kMaxLifetimeMs);
    o.lives = std::clamp(o.lives, kMinLives, kMaxLives);
    o.duration_s = std::clamp(o.duration_s, kMinDurationS, kMaxDurationS);
    o.targets = std::clamp(o.targets, kMinTargets, kMaxTargets);
    if (is_signal(o.stimulus)) {
        o.action = defaults.action;
        o.buttons = defaults.buttons;
        o.moving = defaults.moving;
        o.grows = defaults.grows;
        o.bombs = defaults.bombs;
        o.target_size = defaults.target_size;
        o.lifetime_ms = defaults.lifetime_ms;
        o.targets = defaults.targets;
        o.speedup = defaults.speedup;
    } else if (o.stimulus == Stimulus::Peek) {
        o.action = defaults.action;
        o.buttons = defaults.buttons;
        o.grows = defaults.grows;
        o.bombs = false;
        o.target_size = defaults.target_size;
        o.targets = std::min(o.targets, kMaxEnemies);
        // Дальность и перебежка — только у площадки; у перебежки нет
        // движения и жизни цели (D-66).
        if (o.arena != Arena::Yard) {
            o.range = defaults.range;
            o.dash = defaults.dash;
        }
        if (o.dash != Dash::None) {
            o.moving = defaults.moving;
            o.lifetime_ms = defaults.lifetime_ms;
        }
        // Волна (D-103) — на площадке, без перебежки; место выхода каждого
        // не отмечается и не выдаётся признаками.
        if (o.arena != Arena::Yard || o.dash != Dash::None) o.wave = defaults.wave;
        // Стрейф (D-103) — на площадке, без перебежки и волны; один
        // противник, бег задаёт он сам; стрелять не нужно — префайра и
        // признаков нет.
        if (o.arena != Arena::Yard || o.dash != Dash::None || o.wave) o.strafe = defaults.strafe;
        if (o.strafe != Strafe::None) {
            o.targets = defaults.targets;
            o.moving = defaults.moving;
            o.prefire = defaults.prefire;
            o.cue = defaults.cue;
        }
        // У круга (D-103) шаги перед выходом — всегда, место выхода — вне
        // поля зрения: префайра и признаков нет.
        if (o.wave || o.arena == Arena::Ring) {
            o.prefire = defaults.prefire;
            o.cue = defaults.cue;
        }
    } else if (o.action == Action::Hover) {
        o.buttons = Buttons::Left;
        o.bombs = false;
    }
    if (o.ending == Ending::Lives) {
        o.duration_s = defaults.duration_s;
    } else {
        o.lives = defaults.lives;
        o.speedup = defaults.speedup;
    }
    if (o.stimulus != Stimulus::Peek) {
        o.arena = defaults.arena;
        o.range = defaults.range;
        o.walking = defaults.walking;
        o.prefire = defaults.prefire;
        o.dash = defaults.dash;
        o.wave = defaults.wave;
        o.strafe = defaults.strafe;
    }
    if (o.stimulus != Stimulus::Screen) {
        o.catch_trials = defaults.catch_trials;
        o.choice = defaults.choice;
    }
    // Подсказка у смены цвета, признаки — у 3D (D-86).
    if (o.stimulus != Stimulus::Screen && o.stimulus != Stimulus::Peek) o.cue = defaults.cue;
    return o;
}

std::string options_key(const MeasureOptions& options) {
    const MeasureOptions o = normalized(options);
    std::string key = std::string(stimulus_word(o.stimulus));
    if (o.stimulus == Stimulus::Target) {
        key += std::format(";{};{};{};{};{};size={};life={}", action_word(o.action),
                           buttons_word(o.buttons), o.moving ? "moving" : "still",
                           o.grows ? "grow" : "full", o.bombs ? "bombs" : "nobombs", o.target_size,
                           o.lifetime_ms);
    }
    if (o.stimulus == Stimulus::Peek) {
        key += std::format(";{};life={}", o.moving ? "moving" : "still", o.lifetime_ms);
        // Новые опции 3D — только когда не по умолчанию (D-60, D-61).
        if (o.arena != Arena::Doorway) key += std::format(";{}", arena_word(o.arena));
        if (o.range != Range::Any) key += std::format(";range={}", range_word(o.range));
        if (!o.walking) key += ";nowalk";
    }
    if (o.ending == Ending::Lives) {
        key += std::format(";lives={}", o.lives);
    } else {
        key += std::format(";time={}", o.duration_s);
    }
    if (o.targets > 1) key += std::format(";targets={}", o.targets);
    if (o.speedup) key += ";speedup";
    if (o.catch_trials) key += ";catch";
    if (o.cue) key += ";cue";
    if (o.choice != Buttons::Left) key += std::format(";choice={}", buttons_word(o.choice));
    if (o.prefire) key += ";prefire";
    if (o.dash != Dash::None) key += std::format(";dash={}", dash_word(o.dash));
    if (o.wave) key += ";wave";
    if (o.strafe != Strafe::None) key += std::format(";strafe={}", strafe_word(o.strafe));
    return key;
}

std::vector<std::string> describe(const MeasureOptions& options) {
    const MeasureOptions o = normalized(options);
    std::vector<std::string> lines;
    lines.emplace_back(tr(o.stimulus == Stimulus::Screen ? "Стимул: смена цвета окна"
                          : o.stimulus == Stimulus::Peek  ? "Стимул: 3D"
                          : o.stimulus == Stimulus::Sound ? "Стимул: звук"
                                                          : "Стимул: цель"));
    if (o.choice != Buttons::Left)
        lines.emplace_back(tr(o.choice == Buttons::Four ? "Кнопки: 4 по цвету сигнала"
                                                        : "Кнопки: по цвету сигнала"));
    if (o.catch_trials) lines.emplace_back(tr("Пустые пробы: да"));
    if (o.cue)
        lines.emplace_back(tr(o.stimulus == Stimulus::Peek ? "Признаки: да" : "Подсказка: да"));
    if (o.stimulus == Stimulus::Peek) {
        lines.push_back(trf("Сцена: {}", tr(arena_text(o.arena))));
        if (o.arena == Arena::Yard) lines.push_back(trf("Дальность: {}", tr(range_text(o.range))));
        if (o.dash != Dash::None) lines.push_back(trf("Перебежка: {}", tr(dash_text(o.dash))));
        if (o.wave) lines.emplace_back(tr("Волной: да"));
        if (o.strafe != Strafe::None) lines.push_back(trf("Стрейф: {}", tr(strafe_text(o.strafe))));
        if (o.targets > 1) lines.push_back(trf("Противников сразу: {}", o.targets));
        lines.emplace_back(tr(o.moving ? "Движение: да" : "Движение: нет"));
        lines.push_back(trf("На виду: {} мс", o.lifetime_ms));
        lines.emplace_back(tr(o.walking ? "Ходьба: да" : "Ходьба: нет"));
        if (o.prefire) lines.emplace_back(tr("Префайр: да"));
    }
    if (o.stimulus == Stimulus::Target) {
        lines.emplace_back(
            tr(o.action == Action::Hover ? "Действие: наведение" : "Действие: щелчок"));
        if (o.action == Action::Click)
            lines.emplace_back(tr(o.buttons == Buttons::Four ? "Кнопки: 4 по цвету цели"
                                  : o.buttons == Buttons::Two ? "Кнопки: по цвету цели"
                                                              : "Кнопки: ЛКМ"));
        lines.emplace_back(tr(o.moving ? "Движение: да" : "Движение: нет"));
        lines.emplace_back(tr(o.grows ? "Появление: рост и сжатие" : "Появление: сразу полная"));
        if (o.action == Action::Click) lines.emplace_back(tr(o.bombs ? "Бомбы: да" : "Бомбы: нет"));
        lines.push_back(trf("Размер цели: {} px", o.target_size));
        lines.push_back(trf("Жизнь цели: {} мс", o.lifetime_ms));
        if (o.targets > 1) lines.push_back(trf("Целей сразу: {}", o.targets));
    }
    lines.push_back(o.ending == Ending::Lives ? trf("Окончание: {} жизней", o.lives)
                                              : trf("Окончание: {} с", o.duration_s));
    if (o.speedup) lines.emplace_back(tr("Ускорение: да"));
    return lines;
}

std::string describe_short(const MeasureOptions& options) {
    const MeasureOptions o = normalized(options);
    std::string text;
    if (o.stimulus == Stimulus::Sound) {
        text = tr("звук");
    } else if (o.stimulus == Stimulus::Screen) {
        text = tr("цвет окна");
        if (o.choice == Buttons::Two) text += tr(", по цвету");
        if (o.choice == Buttons::Four) text += tr(", 4 по цвету");
        if (o.catch_trials) text += tr(", пустые пробы");
        if (o.cue) text += tr(", подсказка");
    } else if (o.stimulus == Stimulus::Peek) {
        text = tr(o.arena == Arena::Yard     ? "3D, площадка"
                  : o.arena == Arena::Doors  ? "3D, два прохода"
                  : o.arena == Arena::Ring   ? "3D, круг"
                  : o.arena == Arena::Facade ? "3D, здание"
                                             : "3D, проход");
        if (o.arena == Arena::Yard && o.range != Range::Any)
            text += trf(", {}", tr(range_text(o.range)));
        if (o.dash != Dash::None) text += trf(", перебежка {}", tr(dash_text(o.dash)));
        if (o.wave) text += tr(", волной");
        if (o.strafe != Strafe::None) text += trf(", стрейф {}", tr(strafe_text(o.strafe)));
        if (o.moving) text += tr(", движение");
        if (o.prefire) text += tr(", префайр");
        if (o.cue) text += tr(", признаки");
        text += trf(", {} мс", o.lifetime_ms);
        if (o.targets > 1) text += trf(", противников: {}", o.targets);
        if (!o.walking) text += tr(", без ходьбы");
    } else {
        text = tr(o.action == Action::Hover ? "наведение" : "щелчок");
        if (o.action == Action::Click && o.buttons == Buttons::Two) text += tr(", по цвету");
        if (o.action == Action::Click && o.buttons == Buttons::Four) text += tr(", 4 по цвету");
        if (o.moving) text += tr(", движение");
        text += tr(o.grows ? ", рост" : ", сразу");
        if (o.action == Action::Click && o.bombs) text += tr(", бомбы");
        text += trf(", {} px, {} мс", o.target_size, o.lifetime_ms);
        if (o.targets > 1) text += trf(", целей: {}", o.targets);
    }
    text += o.ending == Ending::Lives ? trf(", {} жизней", o.lives) : trf(", {} с", o.duration_s);
    if (o.speedup) text += tr(", ускорение");
    return text;
}

MeasureOptions preset_options(int index, const PresetSettings& settings) {
    const Preset& preset =
        kPresets.at(static_cast<std::size_t>(std::clamp(index, 0, kPresetCount - 1)));
    MeasureOptions o = preset.options;
    if (!is_signal(o.stimulus)) {
        o.target_size = settings.target_size;
        o.lifetime_ms =
            static_cast<int>(std::lround(settings.lifetime_ms * preset.lifetime_factor));
        o.ending = settings.ending;
    }
    o.lives = settings.lives;
    return normalized(o);
}

namespace {

// Каждое поле опций — visit(&MeasureOptions::поле): сумма заготовок
// сравнивает и переносит их по одному (D-92). Новое поле MeasureOptions —
// сюда же (тест Presets.SumOfBaseAndPresetIsThePreset).
template <typename Visit>
void each_option(Visit&& visit) {
    visit(&MeasureOptions::stimulus);
    visit(&MeasureOptions::action);
    visit(&MeasureOptions::buttons);
    visit(&MeasureOptions::moving);
    visit(&MeasureOptions::grows);
    visit(&MeasureOptions::bombs);
    visit(&MeasureOptions::target_size);
    visit(&MeasureOptions::lifetime_ms);
    visit(&MeasureOptions::ending);
    visit(&MeasureOptions::lives);
    visit(&MeasureOptions::duration_s);
    visit(&MeasureOptions::targets);
    visit(&MeasureOptions::speedup);
    visit(&MeasureOptions::arena);
    visit(&MeasureOptions::range);
    visit(&MeasureOptions::dash);
    visit(&MeasureOptions::walking);
    visit(&MeasureOptions::prefire);
    visit(&MeasureOptions::catch_trials);
    visit(&MeasureOptions::cue);
    visit(&MeasureOptions::choice);
    visit(&MeasureOptions::wave);
    visit(&MeasureOptions::strafe);
}

// Отличия заготовки index от основы её стимула — в опции to.
void add_preset(MeasureOptions& to, int index) {
    const MeasureOptions p = preset_options(index, {});
    const MeasureOptions base = preset_options(preset_base(p.stimulus), {});
    each_option([&](auto field) {
        if (p.*field != base.*field) to.*field = p.*field;
    });
}

// Отличия заготовки index от основы — все в опциях o.
bool keeps_preset(const MeasureOptions& o, int index) {
    const MeasureOptions p = preset_options(index, {});
    const MeasureOptions base = preset_options(preset_base(p.stimulus), {});
    bool kept = true;
    each_option([&](auto field) {
        if (p.*field != base.*field && o.*field != p.*field) kept = false;
    });
    return kept;
}

}  // namespace

int preset_base(Stimulus stimulus) {
    switch (stimulus) {
        case Stimulus::Screen: return 0;
        case Stimulus::Peek: return 5;
        case Stimulus::Sound: return 7;
        case Stimulus::Target: break;
    }
    return 1;
}

std::optional<MeasureOptions> preset_sum(std::span<const int> marks) {
    if (marks.empty()) return std::nullopt;
    MeasureOptions o = preset_options(marks.front(), {});
    for (const int index : marks.subspan(1))
        add_preset(o, index);
    return normalized(o);
}

bool preset_fits(std::span<const int> marks, int index) {
    if (marks.empty() || std::ranges::find(marks, index) != marks.end()) return true;
    if (preset_options(index, {}).stimulus != preset_options(marks.front(), {}).stimulus)
        return false;
    std::vector<int> with(marks.begin(), marks.end());
    with.push_back(index);
    const MeasureOptions sum = preset_sum(with).value_or(MeasureOptions{});
    return std::ranges::all_of(with, [&](int i) { return keeps_preset(sum, i); });
}

std::optional<int> preset_index(const MeasureOptions& options) {
    const MeasureOptions o = normalized(options);
    for (int i = 0; i < kPresetCount; ++i) {
        const MeasureOptions p = normalized(kPresets.at(static_cast<std::size_t>(i)).options);
        if (o.stimulus == p.stimulus && o.action == p.action && o.buttons == p.buttons &&
            o.moving == p.moving && o.grows == p.grows && o.bombs == p.bombs &&
            o.targets == p.targets && o.speedup == p.speedup && o.arena == p.arena &&
            o.range == p.range && o.walking == p.walking && o.catch_trials == p.catch_trials &&
            o.cue == p.cue && o.choice == p.choice && o.prefire == p.prefire && o.dash == p.dash &&
            o.wave == p.wave && o.strafe == p.strafe)
            return i;
    }
    return std::nullopt;
}

int preset_like(const MeasureOptions& options) {
    if (const std::optional<int> i = preset_index(options)) return *i;
    const MeasureOptions o = normalized(options);
    if (o.stimulus == Stimulus::Screen) return 0;
    if (o.stimulus == Stimulus::Sound) return 7;
    if (o.stimulus == Stimulus::Peek)
        return o.prefire                  ? 9
               : o.wave                   ? 11
               : o.strafe != Strafe::None ? 13
               : o.arena == Arena::Ring   ? 12
               : o.arena == Arena::Facade ? 14
               : o.dash != Dash::None     ? 10
               : o.arena == Arena::Yard   ? 6
               : o.arena == Arena::Doors  ? 8
                                          : 5;
    if (o.action == Action::Hover) return 3;
    if (o.buttons != Buttons::Left) return 2;
    if (!o.grows) return 4;
    return 1;
}

namespace {

// 3D без префайра и признаков (D-103): волна, стрейф, круг.
bool exit_hidden(const MeasureOptions& options) {
    const MeasureOptions o = normalized(options);
    return o.wave || o.strafe != Strafe::None || o.arena == Arena::Ring;
}

}  // namespace

bool option_applies(const MeasureOptions& o, OptionRow row) {
    const bool target = o.stimulus == Stimulus::Target;
    const bool peek = o.stimulus == Stimulus::Peek;
    const bool click = target && o.action == Action::Click;
    switch (row) {
        case OptionRow::Stimulus:
        case OptionRow::Ending:
        case OptionRow::Amount: return true;
        // У перебежки бег сам задаёт, сколько противник на виду (D-66); у
        // стрейфа (D-103) — как ходит, и противник один.
        case OptionRow::Moving:
            return target || (peek && o.dash == Dash::None && normalized(o).strafe == Strafe::None);
        case OptionRow::Lifetime: return target || (peek && o.dash == Dash::None);
        case OptionRow::Targets: return target || (peek && normalized(o).strafe == Strafe::None);
        case OptionRow::Arena:
        case OptionRow::Walking: return peek;
        // У волны, стрейфа и круга (D-103) места выхода не отмечаются и не
        // выдаются.
        case OptionRow::Prefire: return peek && !exit_hidden(o);
        case OptionRow::Range:
        case OptionRow::Dash: return peek && o.arena == Arena::Yard;
        case OptionRow::Action:
        case OptionRow::Appear:
        case OptionRow::Size: return target;
        case OptionRow::Buttons: return click || o.stimulus == Stimulus::Screen;
        case OptionRow::Bombs: return click;
        case OptionRow::Speedup: return (target || peek) && o.ending == Ending::Lives;
        case OptionRow::Catch: return o.stimulus == Stimulus::Screen;
        // Подсказка у смены цвета, признаки перед выходом — у 3D (D-86),
        // кроме волны, стрейфа и круга (D-103).
        case OptionRow::Cue: return o.stimulus == Stimulus::Screen || (peek && !exit_hidden(o));
    }
    return false;
}

std::vector<OptionRow> shown_rows(const MeasureOptions& options) {
    std::vector<OptionRow> rows;
    for (int r = 0; r < kOptionRows; ++r)
        if (option_applies(options, static_cast<OptionRow>(r)))
            rows.push_back(static_cast<OptionRow>(r));
    return rows;
}

std::optional<int> shown_row(const MeasureOptions& options, OptionRow row) {
    const std::vector<OptionRow> rows = shown_rows(options);
    const auto it = std::find(rows.begin(), rows.end(), row);
    if (it == rows.end()) return std::nullopt;
    return static_cast<int>(it - rows.begin());
}

bool option_toggles(OptionRow row) {
    return row != OptionRow::Size && row != OptionRow::Lifetime && row != OptionRow::Targets &&
           row != OptionRow::Amount;
}

void toggle_option(MeasureOptions& o, OptionRow row) {
    switch (row) {
        case OptionRow::Stimulus:
            // Звук — четвёртым, после 3D (D-85).
            o.stimulus = o.stimulus == Stimulus::Target   ? Stimulus::Screen
                         : o.stimulus == Stimulus::Screen ? Stimulus::Peek
                         : o.stimulus == Stimulus::Peek   ? Stimulus::Sound
                                                          : Stimulus::Target;
            break;
        case OptionRow::Action:
            o.action = o.action == Action::Click ? Action::Hover : Action::Click;
            break;
        case OptionRow::Buttons: {
            // У смены цвета — выбор по цвету сигнала (D-84).
            Buttons& b = o.stimulus == Stimulus::Screen ? o.choice : o.buttons;
            b = b == Buttons::Left  ? Buttons::Two
                : b == Buttons::Two ? Buttons::Four
                                    : Buttons::Left;
            break;
        }
        case OptionRow::Moving: o.moving = !o.moving; break;
        case OptionRow::Appear: o.grows = !o.grows; break;
        case OptionRow::Bombs: o.bombs = !o.bombs; break;
        case OptionRow::Ending:
            o.ending = o.ending == Ending::Lives ? Ending::Time : Ending::Lives;
            break;
        case OptionRow::Speedup: o.speedup = !o.speedup; break;
        case OptionRow::Arena:
            // По кругу: проход, площадка, два прохода (D-66), круг и здание
            // (D-103).
            o.arena = o.arena == Arena::Doorway ? Arena::Yard
                      : o.arena == Arena::Yard  ? Arena::Doors
                      : o.arena == Arena::Doors ? Arena::Ring
                      : o.arena == Arena::Ring  ? Arena::Facade
                                                : Arena::Doorway;
            break;
        case OptionRow::Range:
            o.range = o.range == Range::Any    ? Range::Near
                      : o.range == Range::Near ? Range::Mid
                      : o.range == Range::Mid  ? Range::Far
                                               : Range::Any;
            break;
        case OptionRow::Dash:
            // Противник на площадке по кругу: выходит, волной, стрейф шагом и
            // бегом (D-103), перебегает шагом, бегом, с ножом (D-66).
            if (o.dash == Dash::None && !o.wave && o.strafe == Strafe::None) {
                o.wave = true;
            } else if (o.wave) {
                o.wave = false;
                o.strafe = Strafe::Walk;
            } else if (o.strafe == Strafe::Walk) {
                o.strafe = Strafe::Run;
            } else {
                o.wave = false;
                o.dash = o.strafe == Strafe::Run ? Dash::Walk
                         : o.dash == Dash::Walk  ? Dash::Run
                         : o.dash == Dash::Run   ? Dash::Knife
                                                 : Dash::None;
                o.strafe = Strafe::None;
            }
            break;
        case OptionRow::Walking: o.walking = !o.walking; break;
        case OptionRow::Prefire: o.prefire = !o.prefire; break;
        case OptionRow::Catch: o.catch_trials = !o.catch_trials; break;
        case OptionRow::Cue: o.cue = !o.cue; break;
        case OptionRow::Size:
        case OptionRow::Lifetime:
        case OptionRow::Targets:
        case OptionRow::Amount: break;
    }
}

void step_option(MeasureOptions& o, OptionRow row, int delta) {
    switch (row) {
        case OptionRow::Size:
            o.target_size =
                std::clamp(o.target_size + delta * kTargetSizeStep, kMinTargetSize, kMaxTargetSize);
            break;
        case OptionRow::Lifetime:
            o.lifetime_ms =
                std::clamp(o.lifetime_ms + delta * kLifetimeStepMs, kMinLifetimeMs, kMaxLifetimeMs);
            break;
        case OptionRow::Targets: {
            // Шаг — от видимого: у 3D не больше kMaxEnemies (D-61).
            const int most = o.stimulus == Stimulus::Peek ? kMaxEnemies : kMaxTargets;
            o.targets = std::clamp(std::min(o.targets, most) + delta, kMinTargets, most);
            break;
        }
        case OptionRow::Amount:
            if (o.ending == Ending::Lives) {
                o.lives = std::clamp(o.lives + delta, kMinLives, kMaxLives);
            } else {
                o.duration_s =
                    std::clamp(o.duration_s + delta * kDurationStepS, kMinDurationS, kMaxDurationS);
            }
            break;
        case OptionRow::Speedup:
        case OptionRow::Arena:
        case OptionRow::Range:
        case OptionRow::Dash:
        case OptionRow::Walking:
        case OptionRow::Prefire:
        case OptionRow::Catch:
        case OptionRow::Cue:
        case OptionRow::Stimulus:
        case OptionRow::Action:
        case OptionRow::Buttons:
        case OptionRow::Moving:
        case OptionRow::Appear:
        case OptionRow::Bombs:
        case OptionRow::Ending: break;
    }
}

std::string_view option_label(const MeasureOptions& o, OptionRow row) {
    switch (row) {
        case OptionRow::Stimulus: return tr("Стимул");
        case OptionRow::Action: return tr("Действие");
        case OptionRow::Buttons: return tr("Кнопки");
        case OptionRow::Moving: return tr("Движение");
        case OptionRow::Appear: return tr("Появление");
        case OptionRow::Bombs: return tr("Бомбы");
        case OptionRow::Size: return tr("Размер цели");
        case OptionRow::Lifetime:
            return tr(o.stimulus == Stimulus::Peek ? "На виду" : "Жизнь цели");
        case OptionRow::Targets:
            return tr(o.stimulus == Stimulus::Peek ? "Противников сразу" : "Целей сразу");
        case OptionRow::Arena: return tr("Сцена");
        case OptionRow::Range: return tr("Дальность");
        case OptionRow::Dash: return tr("Противник");
        case OptionRow::Walking: return tr("Ходьба");
        case OptionRow::Prefire: return tr("Префайр");
        case OptionRow::Catch: return tr("Пустые пробы");
        case OptionRow::Cue: return tr(o.stimulus == Stimulus::Peek ? "Признаки" : "Подсказка");
        case OptionRow::Ending: return tr("Окончание");
        case OptionRow::Amount: return tr(o.ending == Ending::Lives ? "Жизни" : "Время замера");
        case OptionRow::Speedup: return tr("Ускорение");
    }
    return {};
}

std::string option_value(const MeasureOptions& o, OptionRow row) {
    switch (row) {
        case OptionRow::Stimulus:
            return std::string(tr(o.stimulus == Stimulus::Screen  ? "смена цвета окна"
                                  : o.stimulus == Stimulus::Peek  ? "3D"
                                  : o.stimulus == Stimulus::Sound ? "звук"
                                                                  : "цель"));
        case OptionRow::Arena: return std::string(tr(arena_text(o.arena)));
        case OptionRow::Range: return std::string(tr(range_text(o.range)));
        case OptionRow::Dash: return std::string(tr(yard_text(o)));
        case OptionRow::Walking: return std::string(tr(o.walking ? "да" : "нет"));
        case OptionRow::Prefire: return std::string(tr(o.prefire ? "да" : "нет"));
        case OptionRow::Catch: return std::string(tr(o.catch_trials ? "да" : "нет"));
        case OptionRow::Cue: return std::string(tr(o.cue ? "да" : "нет"));
        case OptionRow::Action:
            return std::string(tr(o.action == Action::Hover ? "наведение" : "щелчок"));
        case OptionRow::Buttons:
            if (o.stimulus == Stimulus::Screen)
                return std::string(tr(o.choice == Buttons::Four ? "4 по цвету сигнала"
                                      : o.choice == Buttons::Two ? "по цвету сигнала"
                                                                 : "любая"));
            return std::string(tr(o.buttons == Buttons::Four  ? "4 по цвету цели"
                                  : o.buttons == Buttons::Two ? "по цвету цели"
                                                              : "ЛКМ"));
        case OptionRow::Moving: return std::string(tr(o.moving ? "да" : "нет"));
        case OptionRow::Appear: return std::string(tr(o.grows ? "рост и сжатие" : "сразу полная"));
        case OptionRow::Bombs: return std::string(tr(o.bombs ? "да" : "нет"));
        case OptionRow::Size: return std::format("{} px", o.target_size);
        case OptionRow::Lifetime: return trf("{} мс", o.lifetime_ms);
        // У 3D противников не больше четырёх (D-61, D-103): видно то, с чем
        // пойдёт замер.
        case OptionRow::Targets: return std::format("{}", normalized(o).targets);
        case OptionRow::Ending:
            return std::string(tr(o.ending == Ending::Lives ? "по жизням" : "по времени"));
        case OptionRow::Amount:
            return o.ending == Ending::Lives ? std::format("{}", o.lives)
                                             : trf("{} с", o.duration_s);
        case OptionRow::Speedup: return std::string(tr(o.speedup ? "да" : "нет"));
    }
    return {};
}

int reset_out_of_range(MeasureOptions& o) {
    const MeasureOptions defaults;
    int reset = 0;
    const auto check = [&](int& value, int lo, int hi, int fallback) {
        if (value >= lo && value <= hi) return;
        value = fallback;
        ++reset;
    };
    check(o.target_size, kMinTargetSize, kMaxTargetSize, defaults.target_size);
    check(o.lifetime_ms, kMinLifetimeMs, kMaxLifetimeMs, defaults.lifetime_ms);
    check(o.lives, kMinLives, kMaxLives, defaults.lives);
    check(o.duration_s, kMinDurationS, kMaxDurationS, defaults.duration_s);
    check(o.targets, kMinTargets, kMaxTargets, defaults.targets);
    return reset;
}

TargetRules target_rules(const MeasureOptions& options) {
    const MeasureOptions o = normalized(options);
    TargetRules rules;
    rules.lifetime = ms(static_cast<std::uint64_t>(o.lifetime_ms));
    rules.grows = o.grows;
    // У смены цвета — цвета сигнала по выбору кнопки (D-84).
    const Buttons b = o.stimulus == Stimulus::Screen ? o.choice : o.buttons;
    if (o.action == Action::Click)
        rules.colors = b == Buttons::Four ? 4 : b == Buttons::Two ? 2 : 1;
    rules.moves = o.moving;
    rules.hover = o.action == Action::Hover;
    rules.bombs = o.action == Action::Click && o.bombs;
    rules.top_reserve = rules.colors > 1 ? kDualTopReserve : 0;
    return rules;
}

std::string_view stimulus_word(Stimulus s) {
    switch (s) {
        case Stimulus::Target: return "target";
        case Stimulus::Screen: return "screen";
        case Stimulus::Peek: return "peek";
        case Stimulus::Sound: return "sound";
    }
    return "target";
}

std::string_view action_word(Action a) {
    return a == Action::Hover ? "hover" : "click";
}

std::string_view ending_word(Ending e) {
    return e == Ending::Time ? "time" : "lives";
}

std::string_view buttons_word(Buttons b) {
    switch (b) {
        case Buttons::Left: return "left";
        case Buttons::Two: return "color";
        case Buttons::Four: return "color4";
    }
    return "left";
}

std::optional<Stimulus> parse_stimulus(std::string_view word) {
    if (word == "target") return Stimulus::Target;
    if (word == "screen") return Stimulus::Screen;
    if (word == "peek") return Stimulus::Peek;
    if (word == "sound") return Stimulus::Sound;
    return std::nullopt;
}

std::optional<Action> parse_action(std::string_view word) {
    if (word == "click") return Action::Click;
    if (word == "hover") return Action::Hover;
    return std::nullopt;
}

std::optional<Ending> parse_ending(std::string_view word) {
    if (word == "lives") return Ending::Lives;
    if (word == "time") return Ending::Time;
    return std::nullopt;
}

std::string_view arena_word(Arena a) {
    switch (a) {
        case Arena::Yard: return "yard";
        case Arena::Doors: return "doors";
        case Arena::Ring: return "ring";
        case Arena::Facade: return "facade";
        case Arena::Doorway: break;
    }
    return "doorway";
}

std::string_view range_word(Range r) {
    switch (r) {
        case Range::Near: return "near";
        case Range::Mid: return "mid";
        case Range::Far: return "far";
        case Range::Any: break;
    }
    return "any";
}

std::optional<Arena> parse_arena(std::string_view word) {
    if (word == "doorway") return Arena::Doorway;
    if (word == "yard") return Arena::Yard;
    if (word == "doors") return Arena::Doors;
    if (word == "ring") return Arena::Ring;
    if (word == "facade") return Arena::Facade;
    return std::nullopt;
}

std::string_view dash_word(Dash d) {
    switch (d) {
        case Dash::Walk: return "walk";
        case Dash::Run: return "run";
        case Dash::Knife: return "knife";
        case Dash::None: break;
    }
    return "none";
}

std::string_view strafe_word(Strafe s) {
    switch (s) {
        case Strafe::Walk: return "walk";
        case Strafe::Run: return "run";
        case Strafe::None: break;
    }
    return "none";
}

std::optional<Strafe> parse_strafe(std::string_view word) {
    for (const Strafe s : {Strafe::None, Strafe::Walk, Strafe::Run})
        if (strafe_word(s) == word) return s;
    return std::nullopt;
}

std::optional<Dash> parse_dash(std::string_view word) {
    for (const Dash d : {Dash::None, Dash::Walk, Dash::Run, Dash::Knife})
        if (dash_word(d) == word) return d;
    return std::nullopt;
}

std::optional<Range> parse_range(std::string_view word) {
    for (const Range r : {Range::Any, Range::Near, Range::Mid, Range::Far})
        if (range_word(r) == word) return r;
    return std::nullopt;
}

std::optional<Buttons> parse_buttons(std::string_view word) {
    if (word == "left") return Buttons::Left;
    if (word == "color") return Buttons::Two;
    if (word == "color4") return Buttons::Four;
    return std::nullopt;
}

void write_option_lines(std::string& out, std::string_view prefix, const MeasureOptions& o,
                        std::string_view newline) {
    const auto line = [&](std::string_view key, const auto& value) {
        if (prefix.empty())
            out += std::format("{}={}{}", key, value, newline);
        else
            out += std::format("{}.{}={}{}", prefix, key, value, newline);
    };
    line("stimulus", stimulus_word(o.stimulus));
    line("action", action_word(o.action));
    line("buttons", buttons_word(o.buttons));
    line("moving", o.moving ? 1 : 0);
    line("appear", o.grows ? "grow" : "full");
    line("bombs", o.bombs ? 1 : 0);
    line("size", o.target_size);
    line("lifetime_ms", o.lifetime_ms);
    line("ending", ending_word(o.ending));
    line("lives", o.lives);
    line("duration_s", o.duration_s);
    line("targets", o.targets);
    line("speedup", o.speedup ? 1 : 0);
    line("arena", arena_word(o.arena));
    line("range", range_word(o.range));
    line("dash", dash_word(o.dash));
    line("walking", o.walking ? 1 : 0);
    line("catch", o.catch_trials ? 1 : 0);
    line("cue", o.cue ? 1 : 0);
    line("prefire", o.prefire ? 1 : 0);
    line("choice", buttons_word(o.choice));
    line("wave", o.wave ? 1 : 0);
    line("strafe", strafe_word(o.strafe));
}

std::optional<bool> apply_option(std::string_view key, std::string_view value, MeasureOptions& o) {
    const auto as_int = [&](int& out) {
        const std::optional<int> v = parse_int(value);
        if (v) out = *v;
        return v.has_value();
    };
    const auto as_bool = [&](bool& out) {
        if (value != "0" && value != "1") return false;
        out = value == "1";
        return true;
    };
    const auto as = [&](auto& out, auto parse) {
        const auto v = parse(value);
        if (v) out = *v;
        return v.has_value();
    };
    if (key == "stimulus") return as(o.stimulus, parse_stimulus);
    if (key == "action") return as(o.action, parse_action);
    if (key == "buttons") return as(o.buttons, parse_buttons);
    if (key == "moving") return as_bool(o.moving);
    if (key == "appear") {
        if (value != "grow" && value != "full") return false;
        o.grows = value == "grow";
        return true;
    }
    if (key == "bombs") return as_bool(o.bombs);
    if (key == "size") return as_int(o.target_size);
    if (key == "lifetime_ms") return as_int(o.lifetime_ms);
    if (key == "ending") return as(o.ending, parse_ending);
    if (key == "lives") return as_int(o.lives);
    if (key == "duration_s") return as_int(o.duration_s);
    if (key == "targets") return as_int(o.targets);
    if (key == "speedup") return as_bool(o.speedup);
    if (key == "arena") return as(o.arena, parse_arena);
    if (key == "range") return as(o.range, parse_range);
    if (key == "dash") return as(o.dash, parse_dash);
    if (key == "walking") return as_bool(o.walking);
    if (key == "catch") return as_bool(o.catch_trials);
    if (key == "cue") return as_bool(o.cue);
    if (key == "prefire") return as_bool(o.prefire);
    if (key == "choice") return as(o.choice, parse_buttons);
    if (key == "wave") return as_bool(o.wave);
    if (key == "strafe") return as(o.strafe, parse_strafe);
    return std::nullopt;
}

}  // namespace aim::core
