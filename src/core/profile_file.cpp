#include "core/profile_file.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/catalog.h"
#include "core/palette.h"
#include "core/scenario_file.h"
#include "core/text.h"

namespace aim::core {

namespace {

// Встроенный сценарий и программа каталога в профиле — словом
// (catalog_word, D-105).

}  // namespace

std::string profile_file_name(int profile) {
    return std::format("profile{}.ini", profile);
}

std::string runs_file_name(int profile) {
    return std::format("profile{}_runs.csv", profile);
}

std::string corrupt_backup_file_name(int profile) {
    return std::format("profile{}_corrupt_backup.txt", profile);
}

std::string old_file_name(std::string_view name) {
    const std::size_t sep = name.find('_');
    if (sep == std::string_view::npos) return std::format("old_{}", name);
    return std::format("{}_old{}", name.substr(0, sep), name.substr(sep));
}

bool current_version(std::string_view text, std::string_view version) {
    const std::vector<std::string_view> lines = split_lines(text);
    return lines.empty() || trim(lines.front()) == version;
}

std::string write_profile(const Profile& p, std::string_view newline) {
    std::string out;
    const auto line = [&](std::string_view text) {
        out += text;
        out += newline;
    };
    const Settings& s = p.settings;
    line(kProfileVersionLine);
    line(std::format("tutorial_seen={}", p.tutorial_seen ? 1 : 0));
    line(std::format("average_runs={}", s.average_runs));
    line(std::format("sensitivity={:.2f}", s.sensitivity));
    line(std::format("sound={}", s.sound ? 1 : 0));
    line(std::format("menu_effects={}", s.menu_effects ? 1 : 0));
    line(std::format("textures={}", texture_set_word(s.textures)));
    line(std::format("theme={}", s.theme));
    line(std::format("font={}", s.font == 1 ? "mono" : "condensed"));
    line(std::format("hud={}", s.hud ? 1 : 0));
    line(std::format("replays={}", s.replays ? 1 : 0));
    line(std::format("health_series={}", s.health_series));
    line(std::format("health_survey={}", s.health_survey ? 1 : 0));
    line(std::format("birth_year={}", s.birth_year));
    // Закреплённые (D-109): предустановленный — словом, свой — номером.
    std::string pinned;
    for (const int id : p.pinned) {
        if (!pinned.empty()) pinned += ',';
        pinned += scenario_ref(id);
    }
    line(std::format("pinned={}", pinned));
    const auto pins = static_cast<int>(p.pinned.size());
    line(std::format("selected={}", pins > 0 ? std::clamp(p.selected, 0, pins - 1) + 1 : 0));
    // «Хранить последних» и ступени «Усложнять» (D-87, D-100): ступень,
    // серия, лучшая и ключ правила.
    const auto state = [&](const Scenario& sc, const std::string& prefix, bool always_keep) {
        if (always_keep || sc.keep != kDefaultReplayKeep)
            line(std::format("{}.keep={}", prefix, sc.keep));
        for (std::size_t st = 0; st < sc.adapt.size(); ++st) {
            const AdaptState& a = sc.adapt[st];
            if (!a.rule.empty())
                line(std::format("{}.adapt.{}={},{},{},{}", prefix, st + 1, a.step, a.streak,
                                 a.best, a.rule));
        }
    };
    // Свои — только список (D-97): имя и этапы — в файле сценария его
    // каталога (core/scenario_file.h).
    const auto count = static_cast<int>(p.scenarios.size());
    line(std::format("scenarios={}", count));
    for (int i = 0; i < count; ++i) {
        const Scenario& sc = p.scenarios.at(static_cast<std::size_t>(i));
        const std::string prefix = std::format("scenario.{}", i + 1);
        // Номер — каталог сценария (D-87).
        if (sc.id > 0) line(std::format("{}.id={}", prefix, sc.id));
        state(sc, prefix, true);
    }
    // Предустановленные — только своё у игрока (D-109).
    for (const Scenario& sc : p.presets)
        if (const std::optional<int> entry = preset_entry(sc.id))
            state(sc, std::format("preset.{}", catalog_word(*entry)), false);
    for (std::size_t i = 0; i < kAchievements.size(); ++i)
        line(std::format("achievement.{}={}", kAchievements.at(i).key,
                         p.achievements.at(i) ? 1 : 0));
    return out;
}

namespace {

// Ступень «Усложнять» этапа (D-100): «ступень,серия,лучшая,ключ правила»;
// не то — false. Границы ступеней — по правилу этапа при игре (adapt_sync).
bool read_adapt(std::string_view stage_word, std::string_view value, Scenario& sc) {
    const std::optional<int> stage = parse_int(stage_word);
    if (!stage || *stage < 1 || *stage > kMaxStages) return false;
    std::array<std::string_view, 4> parts{};
    std::string_view rest = value;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const std::size_t comma = i + 1 < parts.size() ? rest.find(',') : std::string_view::npos;
        parts.at(i) = rest.substr(0, comma);
        if (comma == std::string_view::npos) {
            if (i + 1 < parts.size()) return false;
            break;
        }
        rest = rest.substr(comma + 1);
    }
    const std::optional<int> step = parse_int(parts[0]);
    const std::optional<int> streak = parse_int(parts[1]);
    const std::optional<int> best = parse_int(parts[2]);
    if (!step || !streak || !best || parts[3].empty() || *step < 1 || *streak < 0 || *best < 0)
        return false;
    set_adapt_state(
        sc, *stage - 1,
        {.step = *step, .streak = *streak, .best = *best, .rule = std::string(parts[3])});
    return true;
}

// Прочитанное до сборки списка сценариев: ключи списка (D-65, D-109).
struct Reading {
    std::optional<int> count;  // scenarios=; нет — своих нет
    std::optional<int> selected;
    std::optional<std::string_view> pinned;  // нет — по умолчанию
    std::map<int, Scenario> entries;         // scenario.N.*
};

// «Хранить последних» и ступень этапа (D-87, D-100) — поле field
// сценария sc; не то значение — false.
bool apply_state(std::string_view field, std::string_view value, Scenario& sc) {
    // Последних — в границах 0…kMaxReplayKeep (D-87).
    if (field == "keep") {
        const std::optional<int> keep = parse_int(value);
        if (!keep || *keep < 0 || *keep > kMaxReplayKeep) return false;
        sc.keep = *keep;
        return true;
    }
    if (field.starts_with("adapt.")) return read_adapt(field.substr(6), value, sc);
    return true;  // неизвестное поле — пропустить
}

// Сценарий N из ключа «scenario.N.поле»: N — 1…kMaxScenarios, иначе пусто.
std::optional<int> scenario_number(std::string_view key, std::string_view& field) {
    constexpr std::string_view kPrefix = "scenario.";
    if (!key.starts_with(kPrefix)) return std::nullopt;
    const std::string_view rest = key.substr(kPrefix.size());
    const std::size_t dot = rest.find('.');
    if (dot == std::string_view::npos) return std::nullopt;
    const std::optional<int> n = parse_int(rest.substr(0, dot));
    if (!n || *n < 1 || *n > kMaxScenarios) return std::nullopt;
    field = rest.substr(dot + 1);
    return n;
}

// Значение ключа в профиль; false — значение вне смысла: поле остаётся по
// умолчанию.
bool apply(std::string_view key, std::string_view value, Profile& p, Reading& r) {
    Settings& s = p.settings;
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
    if (key == "tutorial_seen") return as_bool(p.tutorial_seen);
    if (key == "average_runs") return as_int(s.average_runs);
    if (key == "sensitivity") {
        const std::optional<double> v = parse_real(value);
        if (v) s.sensitivity = *v;
        return v.has_value();
    }
    if (key == "sound") return as_bool(s.sound);
    if (key == "menu_effects") return as_bool(s.menu_effects);
    if (key == "textures") {
        const std::optional<TextureSet> t = parse_texture_set(value);
        if (t) s.textures = *t;
        return t.has_value();
    }
    if (key == "theme") {
        // Имя темы — имя файла themes/ИМЯ.ini: без разделителей пути и
        // управляющих знаков; иное — поле по умолчанию (найдено фаззингом).
        const bool name_ok = !value.empty() && std::ranges::none_of(value, [](char ch) {
            const auto u = static_cast<unsigned char>(ch);
            return u < 0x20U || u == 0x7FU || ch == '/' || ch == '\\';
        });
        if (name_ok) s.theme = std::string(value);
        return name_ok;
    }
    if (key == "font") {
        if (value != "condensed" && value != "mono") return false;
        s.font = value == "mono" ? 1 : 0;
        return true;
    }
    if (key == "hud") return as_bool(s.hud);
    if (key == "replays") return as_bool(s.replays);
    if (key == "health_series") return as_int(s.health_series);
    if (key == "health_survey") return as_bool(s.health_survey);
    if (key == "birth_year") return as_int(s.birth_year);
    // Список сценариев (D-65).
    if (key == "scenarios") {
        const std::optional<int> n = parse_int(value);
        if (!n || *n < 0) return false;
        r.count = std::min(*n, kMaxScenarios);
        return *n <= kMaxScenarios;
    }
    if (key == "selected") {
        r.selected = parse_int(value);
        return r.selected.has_value();
    }
    if (key == "pinned") {
        r.pinned = value;
        return true;
    }
    std::string_view field;
    if (const std::optional<int> n = scenario_number(key, field)) {
        Scenario& sc = r.entries[*n];
        // Номер вне смысла — новый (number_scenarios).
        if (field == "id") {
            const std::optional<int> id = parse_int(value);
            if (!id || *id < 1 || *id > kMaxScenarioId) return false;
            sc.id = *id;
            return true;
        }
        return apply_state(field, value, sc);
    }
    // Предустановленный (D-109): «preset.слово.поле».
    if (key.starts_with("preset.")) {
        const std::string_view rest = key.substr(7);
        const std::size_t dot = rest.find('.');
        if (dot == std::string_view::npos) return true;
        const std::optional<int> entry = parse_catalog_word(rest.substr(0, dot));
        Scenario* sc = entry ? find_scenario(p, preset_id(*entry)) : nullptr;
        return sc == nullptr || apply_state(rest.substr(dot + 1), value, *sc);
    }
    if (key.starts_with("achievement.")) {
        const std::string_view name = key.substr(12);
        for (std::size_t i = 0; i < kAchievements.size(); ++i)
            if (kAchievements.at(i).key == name) return as_bool(p.achievements.at(i));
    }
    return true;  // неизвестный ключ — пропустить
}

// Свои сценарии 1…count по порядку. Имя и этапы — пусто и по умолчанию,
// пока их не прочтут из файла сценария (D-97).
void build_list(Reading& r, int count, Profile& p, std::vector<std::string>& reset) {
    p.scenarios.clear();
    for (int n = 1; n <= count; ++n) {
        const auto it = r.entries.find(n);
        if (it == r.entries.end()) {
            reset.push_back(std::format("scenario.{}", n));
            continue;
        }
        p.scenarios.push_back(std::move(it->second));
    }
}

// Закреплённые и выбранный (D-109): слово предустановленного или номер
// своего из списка; не то и повтор — в сторону.
void build_pinned(const Reading& r, Profile& p, std::vector<std::string>& reset) {
    if (r.pinned) {
        p.pinned.clear();
        bool bad = false;
        for (const std::string_view raw : split(*r.pinned, ',')) {
            const std::string_view word = trim(raw);
            if (word.empty()) continue;
            const std::optional<int> id = parse_scenario_ref(word);
            if (!id || find_scenario(p, *id) == nullptr || is_pinned(p, *id)) {
                bad = true;
                continue;
            }
            p.pinned.push_back(*id);
        }
        if (bad) reset.emplace_back("pinned");
    }
    const auto size = static_cast<int>(p.pinned.size());
    // Без ключа — как у нового профиля.
    const int selected = r.selected.value_or(p.selected + 1);
    if (size == 0) {
        p.selected = 0;
    } else if (selected < 1 || selected > size) {
        p.selected = 0;
        reset.emplace_back("selected");
    } else {
        p.selected = selected - 1;
    }
}

}  // namespace

LoadedProfile read_profile(std::string_view text) {
    LoadedProfile loaded;
    const std::vector<std::string_view> lines = split_lines(text);
    if (lines.empty() || lines.front() != kProfileVersionLine) {
        loaded.corrupt = true;
        return loaded;
    }
    Profile& p = loaded.profile;
    Reading reading;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const std::string_view raw = lines[i];
        if (raw.empty() || raw.starts_with('#')) continue;
        const std::size_t eq = raw.find('=');
        if (eq == std::string_view::npos) continue;
        const std::string_view key = raw.substr(0, eq);
        if (!apply(key, raw.substr(eq + 1), p, reading)) loaded.reset_fields.emplace_back(key);
    }
    if (reading.count) build_list(reading, *reading.count, p, loaded.reset_fields);
    // Свои без номера — номера по порядку (D-87); затем закреплённые — по
    // номерам.
    number_scenarios(p.scenarios);
    build_pinned(reading, p, loaded.reset_fields);
    if (reset_out_of_range(p.settings) > 0) loaded.reset_fields.emplace_back("settings");
    return loaded;
}

std::string runs_file_header(std::string_view newline) {
    return std::format("{}{}{}{}", kRunsVersionLine, newline, kRunsHeader, newline);
}

std::string app_state_file_name() {
    return "aim_trainer.ini";
}

namespace {

// Окно в aim_trainer.ini (D-53): координаты рабочего стола и размер.
constexpr int kWindowCoordLimit = 100'000;
constexpr int kWindowSizeLimit = 100'000;

}  // namespace

std::string write_app_state(const AppState& state, std::string_view newline) {
    std::string out = std::format("[App]{}LastProfile={}{}", newline, state.last_profile, newline);
    if (!state.data_dir.empty()) out += std::format("DataDir={}{}", state.data_dir, newline);
    if (state.language) out += std::format("Language={}{}", lang_word(*state.language), newline);
    if (const std::optional<WindowState>& w = state.window) {
        out +=
            std::format("WindowX={}{}WindowY={}{}WindowWidth={}{}WindowHeight={}{}", w->window.x,
                        newline, w->window.y, newline, w->window.w, newline, w->window.h, newline);
        out += std::format("WindowMaximized={}{}WindowFullscreen={}{}", w->maximized ? 1 : 0,
                           newline, w->fullscreen ? 1 : 0, newline);
    }
    // Наборы оборудования (D-89): по номеру с 1.
    for (std::size_t i = 0; i < state.hardware.size(); ++i) {
        const HardwareSet& h = state.hardware[i];
        const std::size_t n = i + 1;
        out +=
            std::format("Hardware.{}.Name={}{}Hardware.{}.MonitorMs={}{}Hardware.{}.MouseMs={}{}",
                        n, h.name, newline, n, h.monitor_ms, newline, n, h.mouse_ms, newline);
        out += std::format("Hardware.{}.Method={}{}Hardware.{}.Date={:04}-{:02}-{:02}{}", n,
                           method_word(h.method), newline, n, h.date.year, h.date.month, h.date.day,
                           newline);
    }
    if (state.hardware_selected > 0)
        out += std::format("HardwareSelected={}{}", state.hardware_selected, newline);
    // Раскладка «Конструктора» (D-110) — когда её меняли.
    if (const std::optional<DockLayout>& dock = state.dock)
        for (const auto& [key, value] : dock_lines(*dock))
            out += std::format("{}={}{}", key, value, newline);
    // Нейросеть (D-98) — когда её трогали; ключа здесь нет.
    if (const AiSettings& ai = state.ai; ai != AiSettings{}) {
        out += std::format("AiProvider={}{}", provider_word(ai.provider), newline);
        for (int i = 0; i < kProviderCount; ++i) {
            const std::string& model = ai.models.at(static_cast<std::size_t>(i));
            if (!model.empty())
                out += std::format("AiModel.{}={}{}", provider_word(static_cast<Provider>(i)),
                                   model, newline);
        }
        if (!ai.url.empty()) out += std::format("AiUrl={}{}", ai.url, newline);
        out += std::format("AiRequestsPerDay={}{}", ai.requests_per_day, newline);
        const LocalTime& d = ai.usage.day;
        out += std::format("AiDay={:04}-{:02}-{:02}{}AiRequests={}{}", d.year, d.month, d.day,
                           newline, ai.usage.requests, newline);
        out += std::format("AiTokensDay={}{}AiTokensTotal={}{}", ai.usage.tokens_day, newline,
                           ai.usage.tokens_total, newline);
        // Путь к ffmpeg (D-99) — путь программы, не данные игрока.
        if (!ai.ffmpeg.empty()) out += std::format("AiFfmpeg={}{}", ai.ffmpeg, newline);
    }
    return out;
}

namespace {

// Наборы оборудования (D-89): Hardware.N.Ключ=значение, N — 1…kMaxHardwareSets;
// без имени — не набор; выбранный — HardwareSelected.
void read_hardware(std::string_view text, AppState& state) {
    std::map<int, HardwareSet> sets;
    std::optional<int> selected;
    for (const std::string_view raw : split_lines(text)) {
        if (raw.starts_with("HardwareSelected=")) {
            selected = parse_int(raw.substr(17));
            continue;
        }
        if (!raw.starts_with("Hardware.")) continue;
        const std::string_view rest = raw.substr(9);
        const std::size_t dot = rest.find('.');
        const std::size_t eq = rest.find('=');
        if (dot == std::string_view::npos || eq == std::string_view::npos || eq < dot) continue;
        const std::optional<int> n = parse_int(rest.substr(0, dot));
        if (!n || *n < 1 || *n > kMaxHardwareSets) continue;
        const std::string_view key = rest.substr(dot + 1, eq - dot - 1);
        const std::string_view value = rest.substr(eq + 1);
        HardwareSet& h = sets[*n];
        if (key == "Name") {
            h.name = clean_hardware_name(value);
        } else if (key == "MonitorMs") {
            h.monitor_ms = clamp_correction(parse_real(value).value_or(0.0), kMaxMonitorMs);
        } else if (key == "MouseMs") {
            h.mouse_ms = clamp_correction(parse_real(value).value_or(0.0), kMaxMouseMs);
        } else if (key == "Method") {
            h.method = parse_method(value).value_or(HardwareMethod::Numbers);
        } else if (key == "Date" && value.size() == 10 && value[4] == '-' && value[7] == '-') {
            const std::optional<int> y = parse_int(value.substr(0, 4));
            const std::optional<int> m = parse_int(value.substr(5, 2));
            const std::optional<int> d = parse_int(value.substr(8, 2));
            if (y && m && d && *m >= 1 && *m <= 12 && *d >= 1 && *d <= 31)
                h.date = {.year = *y, .month = *m, .day = *d};
        }
    }
    // Номер выбранного — в файле; наборы без имени выпадают, номер — за ним.
    for (const auto& [n, h] : sets) {
        if (h.name.empty()) continue;
        state.hardware.push_back(h);
        if (selected == n) state.hardware_selected = static_cast<int>(state.hardware.size());
    }
}

}  // namespace

namespace {

// Нейросеть (D-98): значение вне смысла — по умолчанию.
void read_ai(std::string_view text, AiSettings& ai) {
    const auto count = [](std::string_view v) -> long long {
        const std::optional<std::int64_t> n = parse_i64(v);
        return n && *n >= 0 ? *n : 0;
    };
    for (const std::string_view raw : split_lines(text)) {
        const std::size_t eq = raw.find('=');
        if (!raw.starts_with("Ai") || eq == std::string_view::npos) continue;
        const std::string_view key = raw.substr(0, eq);
        const std::string_view value = raw.substr(eq + 1);
        if (key == "AiProvider") {
            ai.provider = parse_provider(value).value_or(Provider::Anthropic);
        } else if (key.starts_with("AiModel.")) {
            const std::optional<Provider> p = parse_provider(key.substr(8));
            if (p && model_valid(value))
                ai.models.at(static_cast<std::size_t>(*p)) = std::string(value);
        } else if (key == "AiUrl") {
            if (url_text_valid(value)) ai.url = std::string(value);
        } else if (key == "AiRequestsPerDay") {
            const std::optional<int> n = parse_int(value);
            if (n && *n >= kMinAiRequestsPerDay && *n <= kMaxAiRequestsPerDay)
                ai.requests_per_day = *n;
        } else if (key == "AiDay") {
            if (const std::optional<LocalTime> d = parse_when(value, "00:00:00")) ai.usage.day = *d;
        } else if (key == "AiRequests") {
            const std::optional<int> n = parse_int(value);
            ai.usage.requests = n && *n >= 0 ? *n : 0;
        } else if (key == "AiTokensDay") {
            ai.usage.tokens_day = count(value);
        } else if (key == "AiTokensTotal") {
            ai.usage.tokens_total = count(value);
        } else if (key == "AiFfmpeg") {
            if (ffmpeg_path_valid(value)) ai.ffmpeg = std::string(value);
        }
    }
}

}  // namespace

AppState read_app_state(std::string_view text) {
    AppState state;
    // Окно: числа — по ключам, затем проверка, что их хватает.
    std::optional<int> x;
    std::optional<int> y;
    std::optional<int> w;
    std::optional<int> h;
    WindowState window;
    std::optional<std::string_view> dock_columns;
    std::optional<std::string_view> dock_heights;
    std::optional<std::string_view> dock_collapsed;
    const auto coord = [](std::string_view v) -> std::optional<int> {
        const std::optional<int> n = parse_int(v);
        if (!n || *n < -kWindowCoordLimit || *n > kWindowCoordLimit) return std::nullopt;
        return n;
    };
    const auto size = [](std::string_view v) -> std::optional<int> {
        const std::optional<int> n = parse_int(v);
        if (!n || *n < 1 || *n > kWindowSizeLimit) return std::nullopt;
        return n;
    };
    for (const std::string_view raw : split_lines(text)) {
        if (raw.starts_with("LastProfile=")) {
            const std::optional<int> n = parse_int(raw.substr(12));
            if (n && *n >= 1 && *n <= kProfileCount) state.last_profile = *n;
        } else if (raw.starts_with("DataDir=")) {
            state.data_dir = std::string(raw.substr(8));
        } else if (raw.starts_with("Language=")) {
            state.language = parse_lang(raw.substr(9));
        } else if (raw.starts_with("WindowX=")) {
            x = coord(raw.substr(8));
        } else if (raw.starts_with("WindowY=")) {
            y = coord(raw.substr(8));
        } else if (raw.starts_with("WindowWidth=")) {
            w = size(raw.substr(12));
        } else if (raw.starts_with("WindowHeight=")) {
            h = size(raw.substr(13));
        } else if (raw.starts_with("WindowMaximized=")) {
            window.maximized = raw.substr(16) == "1";
        } else if (raw.starts_with("WindowFullscreen=")) {
            window.fullscreen = raw.substr(17) == "1";
        } else if (raw.starts_with("DockColumns=")) {
            dock_columns = raw.substr(12);
        } else if (raw.starts_with("DockHeights=")) {
            dock_heights = raw.substr(12);
        } else if (raw.starts_with("DockCollapsed=")) {
            dock_collapsed = raw.substr(14);
        }
    }
    if (dock_columns && dock_heights)
        state.dock = parse_dock(*dock_columns, *dock_heights, dock_collapsed.value_or(""));
    if (x && y && w && h) {
        window.window = {.x = *x, .y = *y, .w = *w, .h = *h};
        state.window = window;
    }
    read_hardware(text, state);
    read_ai(text, state.ai);
    return state;
}

namespace {

// prefix, затем цифры, затем suffix.
bool numbered(std::string_view name, std::string_view prefix, std::string_view suffix) {
    if (name.size() <= prefix.size() + suffix.size() || !name.starts_with(prefix) ||
        !name.ends_with(suffix))
        return false;
    const std::string_view digits =
        name.substr(prefix.size(), name.size() - prefix.size() - suffix.size());
    return std::all_of(digits.begin(), digits.end(), [](char c) { return c >= '0' && c <= '9'; });
}

}  // namespace

bool is_player_file(std::string_view name) {
    if (is_scenario_export(name)) return true;
    if (numbered(name, "profile", ".ini") || numbered(name, "profile", "_runs.csv") ||
        numbered(name, "profile", "_health.csv") ||
        numbered(name, "profile", "_scenario_runs.csv") ||
        numbered(name, "profile", "_old_runs.csv") ||
        numbered(name, "profile", "_old_health.csv") ||
        numbered(name, "profile", "_old_scenario_runs.csv") ||
        numbered(name, "profile", "_corrupt_backup.txt"))
        return true;
    // export_profileN_ГГГГММДД.csv
    if (name.size() <= 18 || !name.starts_with("export_profile") || !name.ends_with(".csv"))
        return false;
    const std::string_view middle = name.substr(14, name.size() - 14 - 4);
    const std::size_t sep = middle.find('_');
    if (sep == std::string_view::npos || sep == 0 || middle.size() - sep - 1 != 8) return false;
    return std::all_of(middle.begin(), middle.end(),
                       [](char c) { return c == '_' || (c >= '0' && c <= '9'); }) &&
           middle.find('_', sep + 1) == std::string_view::npos;
}

std::string backup_folder_name(const LocalTime& when, int attempt) {
    std::string name = std::format("backup_{:04}{:02}{:02}_{:02}{:02}", when.year, when.month,
                                   when.day, when.hour, when.minute);
    if (attempt > 1) name += std::format("_{}", attempt);
    return name;
}

}  // namespace aim::core
