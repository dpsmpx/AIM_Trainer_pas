// Разбор файлов игрока на испорченном тексте (AUD-49): мутации верных
// файлов — профиля, последнего профиля, истории, реплея, темы, кода
// сценария (D-97, D-111), ответа нейросети в JSON и ответов поставщиков
// (D-98) — замена, вставка и удаление байтов, обрезка, повтор и
// перестановка строк — не роняют разбор и не дают неопределённого
// поведения (пресет linux-asan: ASan и UBSan). Что прочитано из
// испорченного файла, то пишется и читается снова тем же: в память не
// попадает ничего, что не переживёт записи.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "core/ai_provider.h"
#include "core/game.h"
#include "core/json.h"
#include "core/profile_file.h"
#include "core/replay.h"
#include "core/runs.h"
#include "core/scenario_code.h"
#include "core/theme.h"

namespace aim::core {
namespace {

constexpr int kRounds = 3000;

// Знаки, которыми портится файл: цифры, разделители форматов, знаки
// чисел, кириллица, переводы строк, ноль.
constexpr std::string_view kNoise = "0123456789-+.,;=#e\r\n \tx\xd0\xb0\0";

class Mutator {
public:
    explicit Mutator(std::uint32_t seed) : rng_(seed) {}

    std::string operator()(std::string text) {
        const int edits = pick(1, 6);
        for (int i = 0; i < edits; ++i)
            edit(text);
        return text;
    }

private:
    int pick(int lo, int hi) { return std::uniform_int_distribution<int>(lo, hi)(rng_); }
    std::size_t at(const std::string& s) {
        return s.empty() ? 0 : static_cast<std::size_t>(pick(0, static_cast<int>(s.size()) - 1));
    }
    char noise() { return kNoise[static_cast<std::size_t>(pick(0, kNoise.size() - 1))]; }

    void edit(std::string& s) {
        switch (pick(0, 6)) {
            case 0:
                if (!s.empty()) s[at(s)] = noise();
                break;
            case 1: s.insert(at(s), 1, noise()); break;
            case 2:
                if (!s.empty()) s.erase(at(s), static_cast<std::size_t>(pick(1, 8)));
                break;
            case 3: s.resize(at(s)); break;  // обрыв записи
            case 4: {                        // строка ещё раз
                const std::size_t from = s.rfind('\n', at(s));
                const std::size_t begin = from == std::string::npos ? 0 : from + 1;
                const std::size_t end = s.find('\n', begin);
                s.insert(begin, s.substr(begin, end == std::string::npos ? std::string::npos
                                                                         : end - begin + 1));
                break;
            }
            case 5: {  // огромное число
                s.insert(at(s), "99999999999999999999999");
                break;
            }
            default: {  // поменять местами два куска
                const std::size_t a = at(s);
                const std::size_t b = at(s);
                if (a < b) std::swap(s[a], s[b]);
                break;
            }
        }
    }

    std::mt19937 rng_;
};

RunRecord sample_run() {
    RunRecord r;
    r.when = {.year = 2026, .month = 10, .day = 17, .hour = 12, .minute = 30, .second = 5};
    r.summary.options = preset_options(2, PresetSettings{});
    r.summary.seed = 1234567890123ULL;
    r.summary.score = 321;
    r.summary.hits = 20;
    r.summary.shots = 24;
    r.summary.misses = 4;
    r.summary.expired = 3;
    r.summary.max_combo = 9;
    r.summary.accuracy = 83.3;
    r.summary.avg_reaction_ms = 412.5;
    r.summary.median_reaction_ms = 399;
    r.summary.precision = 71.2;
    r.summary.duration_ms = 30'000;
    r.summary.end = EndReason::Lives;
    return r;
}

TEST(ParseFuzz, Profile) {
    Profile p;
    p.settings.theme = "проба";
    p.achievements.at(1) = true;
    const std::string text = write_profile(p, "\r\n");
    Mutator mutate(1);
    for (int i = 0; i < kRounds; ++i) {
        const LoadedProfile loaded = read_profile(mutate(text));
        const LoadedProfile again = read_profile(write_profile(loaded.profile, "\n"));
        EXPECT_FALSE(again.corrupt) << i;
        EXPECT_TRUE(again.reset_fields.empty()) << i;
        EXPECT_EQ(write_profile(again.profile, "\n"), write_profile(loaded.profile, "\n")) << i;
    }
}

TEST(ParseFuzz, AppState) {
    const std::string text = write_app_state(
        AppState{.last_profile = 3,
                 .data_dir = "D:/Игры/",
                 .window = WindowState{.window = {.x = -10, .y = 20, .w = 1280, .h = 720},
                                       .maximized = true,
                                       .fullscreen = false},
                 .language = {},
                 .hardware = {},
                 .hardware_selected = 0,
                 .ai = {},
                 .dock = {}},
        "\n");
    Mutator mutate(2);
    for (int i = 0; i < kRounds; ++i) {
        const AppState state = read_app_state(mutate(text));
        const AppState again = read_app_state(write_app_state(state, "\n"));
        EXPECT_EQ(again.last_profile, state.last_profile) << i;
    }
}

TEST(ParseFuzz, Runs) {
    std::string csv = runs_file_header("\n");
    RunRecord r = sample_run();
    for (int i = 0; i < kPresetCount; ++i) {
        csv += run_line(r) + "\n";
        r.summary.score += 7;
        r.summary.options = preset_options(i, PresetSettings{});
    }
    // 3D на площадке со всеми опциями не по умолчанию (D-60, D-61).
    r.summary.options.range = Range::Far;
    r.summary.options.walking = false;
    r.summary.options.targets = 3;
    csv += run_line(r) + "\n";
    // Смена цвета с пустыми пробами (D-83).
    r.summary.options = preset_options(0, PresetSettings{});
    r.summary.options.catch_trials = true;
    r.summary.misses = 2;
    r.summary.catch_trials = 3;
    r.summary.catch_clicks = 1;
    csv += run_line(r) + "\n";
    // И с подсказкой (D-86).
    r.summary.options.cue = true;
    r.summary.cue_false = 2;
    r.summary.cue_false_clicks = 1;
    csv += run_line(r) + "\n";
    // И с выбором кнопки (D-84).
    r.summary.options.choice = Buttons::Two;
    r.summary.misses = 3;
    r.summary.choice_errors = 1;
    csv += run_line(r) + "\n";
    Mutator mutate(3);
    for (int i = 0; i < kRounds; ++i) {
        std::size_t skipped = 0;
        const std::vector<RunRecord> runs = read_runs(mutate(csv), &skipped);
        for (const RunRecord& run : runs) {
            const std::optional<RunRecord> again = parse_run_line(run_line(run));
            ASSERT_TRUE(again.has_value()) << i << ": " << run_line(run);
            EXPECT_EQ(run_line(again.value_or(RunRecord{})), run_line(run)) << i;
        }
    }
}

TEST(ParseFuzz, Replay) {
    Replay replay;
    replay.run = sample_run();
    replay.run.summary.options = preset_options(6, PresetSettings{});
    for (int i = 0; i < 40; ++i) {
        // Клавиши хода 3D — в части шагов кадра (D-60).
        replay.steps.push_back({.kind = ReplayStepKind::Update,
                                .at = i * 7'000'000LL,
                                .time = i * 7'000'000LL,
                                .point = {100.5 + i, 200.25},
                                .walk = static_cast<std::uint8_t>(i % 3 == 0 ? 0 : i % 16),
                                .button = MouseButton::Left,
                                .reason = EndReason::None});
        if (i % 5 == 0)
            replay.steps.push_back({.kind = ReplayStepKind::Click,
                                    .at = i * 7'000'000LL,
                                    .time = i * 7'000'000LL - 1'000,
                                    .point = {101, 202},
                                    .button = i % 10 == 0 ? MouseButton::Right : MouseButton::Left,
                                    .reason = EndReason::None});
    }
    replay.steps.push_back({.kind = ReplayStepKind::Finish,
                            .at = 280'000'000LL,
                            .time = 280'000'000LL,
                            .point = {},
                            .button = MouseButton::Left,
                            .reason = EndReason::GaveUp});
    const std::string text = write_replay(replay);
    ASSERT_TRUE(read_replay(text).has_value());
    Mutator mutate(4);
    for (int i = 0; i < kRounds; ++i) {
        const std::optional<Replay> read = read_replay(mutate(text));
        if (!read) continue;
        const std::optional<Replay> again = read_replay(write_replay(*read));
        ASSERT_TRUE(again.has_value()) << i;
        EXPECT_EQ(again.value_or(Replay{}).steps, read->steps) << i;
    }
}

TEST(ParseFuzz, Theme) {
    const std::string text = "base=neon\n" + write_theme(kThemes.back().theme);
    Mutator mutate(5);
    for (int i = 0; i < kRounds; ++i) {
        const ParsedTheme parsed = read_theme(mutate(text));
        const ParsedTheme again = read_theme(write_theme(parsed.theme));
        EXPECT_EQ(again.bad_lines, 0) << i;
        EXPECT_EQ(write_theme(again.theme), write_theme(parsed.theme)) << i;
    }
}

TEST(ParseFuzz, Scenario) {
    std::vector<Stage> stages(3);
    stages[0].variants.front().stimulus = Stimulus::Screen;
    stages[0].pass_reaction_ms = 300;
    stages[1].variants.push_back(preset_options(5, PresetSettings{}));
    stages[2].pass_accuracy = 75;
    const ScenarioAbout about{.description = "Проба описания",
                              .difficulty = Difficulty::Hard,
                              .tags = {"разминка", "CS2"},
                              .version = 4,
                              .author = "автор"};
    const std::string text = write_scenario_code("Проба", stages, about, "\r\n");
    Mutator mutate(6);
    for (int i = 0; i < kRounds; ++i) {
        const ScenarioCode read = read_scenario_code(mutate(text), CodeMode::Lenient);
        if (!read.ok) continue;
        const ScenarioCode again = read_scenario_code(
            write_scenario_code(read.name, read.stages, read.about), CodeMode::Lenient);
        EXPECT_TRUE(again.ok) << i;
        EXPECT_EQ(again.name, read.name) << i;
        EXPECT_EQ(again.stages, read.stages) << i;
        EXPECT_EQ(again.about, read.about) << i;
        const std::vector<std::string> expected =
            read.name.empty() ? std::vector<std::string>{"name"} : std::vector<std::string>{};
        EXPECT_EQ(again.reset, expected) << i;
    }
}

TEST(ParseFuzz, Json) {
    // Ответ поставщика — недоверенный текст (D-98).
    const std::string text =
        "{\"content\":[{\"type\":\"tool_use\",\"name\":\"set_option\",\"input\":"
        "{\"stage\":1,\"variant\":2,\"key\":\"size\",\"value\":-40.5e1}}],"
        "\"text\":\"Этап \\u0031\\n\\ud83c\\udfaf\",\"ok\":[true,false,null],"
        "\"usage\":{\"input_tokens\":1200,\"output_tokens\":0}}";
    ASSERT_TRUE(parse_json(text).has_value());
    Mutator mutate(7);
    for (int i = 0; i < kRounds; ++i) {
        const std::optional<Json> read = parse_json(mutate(text));
        if (!read) continue;
        const std::string written = write_json(*read);
        const std::optional<Json> again = parse_json(written);
        if (!again) {
            ADD_FAILURE() << i << ": " << written;
            continue;
        }
        EXPECT_EQ(*again, *read) << i;
        EXPECT_EQ(write_json(*again), written) << i;
    }
}

TEST(ParseFuzz, ProviderReply) {
    // Ответ поставщика — недоверенный текст: разбор не падает, вызовы
    // операций — с именем и параметрами-объектом или с bad_args.
    const std::pair<Provider, std::string_view> replies[] = {
        {Provider::Anthropic,
         R"({"content":[{"type":"thinking","thinking":"","signature":"s"},{"type":"text","text":"Т"},)"
         R"({"type":"tool_use","id":"t1","name":"add_stage","input":{"options":{"size":30}}}],)"
         R"("stop_reason":"tool_use","usage":{"input_tokens":10,"output_tokens":5}})"},
        {Provider::OpenAI,
         R"({"status":"completed","output":[{"type":"reasoning","id":"rs","encrypted_content":"x"},)"
         R"({"type":"function_call","call_id":"c1","name":"set_name","arguments":"{\"name\":\"Я\"}"},)"
         R"({"type":"message","content":[{"type":"output_text","text":"Да"}]}],)"
         R"("usage":{"input_tokens":1,"output_tokens":2}})"},
        {Provider::Gemini,
         R"({"status":"requires_action","steps":[{"type":"thought","signature":"s"},)"
         R"({"type":"function_call","id":"g1","name":"move_stage","arguments":{"stage":2,"to":1}}],)"
         R"("usage":{"total_input_tokens":3,"total_output_tokens":4}})"},
        {Provider::Custom,
         R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","content":null,)"
         R"("tool_calls":[{"id":"c","type":"function","function":{"name":"remove_stage",)"
         R"("arguments":"{\"stage\":1}"}}]}}],"usage":{"prompt_tokens":5,"completion_tokens":6}})"},
    };
    Mutator mutate(8);
    for (const auto& [provider, text] : replies) {
        ASSERT_TRUE(parse_reply(provider, 200, text).ok) << provider_word(provider);
        for (int i = 0; i < kRounds; ++i) {
            const ProviderReply r = parse_reply(provider, 200, mutate(std::string(text)));
            if (!r.ok) {
                EXPECT_FALSE(r.error.empty()) << i;
                continue;
            }
            for (const ToolCall& call : r.calls)
                EXPECT_TRUE(call.args.kind() == Json::Kind::Object || !call.bad_args.empty()) << i;
            EXPECT_GE(r.tokens_in, 0) << i;
            EXPECT_GE(r.tokens_out, 0) << i;
        }
    }
}

}  // namespace
}  // namespace aim::core
