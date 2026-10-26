#include "core/scenario_ops.h"

#include <gtest/gtest.h>

#include <format>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "core/lang.h"

namespace aim::core {
namespace {

Json args(std::string_view text) {
    std::optional<Json> j = parse_json(text);
    if (!j) {
        ADD_FAILURE() << text;
        return Json{};
    }
    return std::move(*j);
}

std::string error_of(const OperationResult& r) {
    const Json* e = r.reply.find("error");
    return e != nullptr && e->as_string() != nullptr ? *e->as_string() : std::string{};
}

ScenarioDraft two_stages() {
    ScenarioDraft d;
    d.name = "Разминка";
    d.stages.resize(2);
    d.stages[1].variants.front().stimulus = Stimulus::Screen;
    return d;
}

TEST(ScenarioOps, OperationsAreObjectSchemas) {
    const std::vector<OperationSpec> ops = scenario_operations();
    std::set<std::string_view> names;
    for (const OperationSpec& op : ops) {
        EXPECT_TRUE(names.insert(op.name).second) << op.name;
        EXPECT_FALSE(op.description.empty()) << op.name;
        EXPECT_EQ(op.parameters.string_at("type"), "object") << op.name;
        ASSERT_NE(op.parameters.find("properties"), nullptr) << op.name;
        // Схема — верный JSON: записанная читается той же.
        const std::optional<Json> again = parse_json(write_json(op.parameters));
        if (again)
            EXPECT_EQ(*again, op.parameters) << op.name;
        else
            ADD_FAILURE() << op.name;
        // Каждая операция известна apply_operation.
        ScenarioDraft d;
        const OperationResult r = apply_operation(d, op.name, Json::object());
        EXPECT_EQ(error_of(r).find("unknown operation"), std::string::npos) << op.name;
    }
    EXPECT_EQ(names, (std::set<std::string_view>{
                         "get_scenario", "set_name", "set_description", "add_stage", "remove_stage",
                         "move_stage", "add_variant", "remove_variant", "set_options",
                         "set_condition", "set_adaptation", "mark_confidence"}));
}

TEST(ScenarioOps, OptionsSchemaListsEveryOption) {
    const std::vector<OperationSpec> ops = scenario_operations();
    const auto set_options = std::ranges::find(ops, "set_options", &OperationSpec::name);
    ASSERT_NE(set_options, ops.end());
    const Json* options = set_options->parameters.find("properties")->find("options");
    ASSERT_NE(options, nullptr);
    const Json* props = options->find("properties");
    ASSERT_NE(props, nullptr);
    std::string written;
    write_option_lines(written, {}, MeasureOptions{}, "\n");
    // Каждая опция файла сценария — в схеме, и наоборот.
    std::size_t keys = 0;
    for (const std::string_view line :
         {"stimulus", "action", "buttons",    "moving",  "appear",  "bombs", "size",  "lifetime_ms",
          "ending",   "lives",  "duration_s", "targets", "speedup", "arena", "range", "dash",
          "walking",  "catch",  "cue",        "prefire", "choice",  "wave",  "strafe"}) {
        EXPECT_NE(written.find(std::string(line) + "="), std::string::npos) << line;
        EXPECT_NE(props->find(line), nullptr) << line;
        ++keys;
    }
    EXPECT_EQ(props->members().size(), keys);
    const Json* size = props->find("size");
    EXPECT_EQ(size->string_at("type"), "integer");
    EXPECT_EQ(size->find("minimum")->as_int(), kMinTargetSize);
    EXPECT_EQ(size->find("maximum")->as_int(), kMaxTargetSize);
    EXPECT_EQ(props->find("stimulus")->find("enum")->items().size(), 4U);
    EXPECT_EQ(props->find("bombs")->string_at("type"), "boolean");
}

TEST(ScenarioOps, InstructionsNameOptionsAndLimits) {
    const std::string text = scenario_instructions();
    for (const char* key :
         {"stimulus", "arena",  "range", "dash",   "action",      "buttons",    "choice",
          "moving",   "appear", "bombs", "size",   "lifetime_ms", "targets",    "walking",
          "prefire",  "catch",  "cue",   "ending", "lives",       "duration_s", "speedup"})
        EXPECT_NE(text.find(std::string("- ") + key + ":"), std::string::npos) << key;
    EXPECT_NE(text.find("integer 20..60"), std::string::npos);
    EXPECT_NE(text.find("1-10 stages"), std::string::npos);
    EXPECT_NE(text.find("1-4 variants"), std::string::npos);
}

TEST(ScenarioOps, OptionsJsonOnlyApplying) {
    const Json target = options_json(MeasureOptions{});
    EXPECT_EQ(write_json(target),
              R"({"stimulus":"target","action":"click","buttons":"left","moving":false,)"
              R"("appear":"grow","bombs":true,"size":40,"lifetime_ms":1000,"targets":1,)"
              R"("ending":"lives","lives":15,"speedup":false})");
    MeasureOptions screen;
    screen.stimulus = Stimulus::Screen;
    screen.ending = Ending::Time;
    EXPECT_EQ(write_json(options_json(screen)),
              R"({"stimulus":"screen","choice":"left","catch":false,"cue":false,)"
              R"("ending":"time","duration_s":60})");
}

TEST(ScenarioOps, ScenarioJson) {
    ScenarioDraft d = two_stages();
    d.stages[0].pass_accuracy = 80;
    d.description = "Две разминки";
    const Json j = scenario_json(d);
    EXPECT_EQ(j.string_at("name"), "Разминка");
    EXPECT_EQ(j.string_at("description"), "Две разминки");
    const Json* stages = j.find("stages");
    ASSERT_NE(stages, nullptr);
    ASSERT_EQ(stages->items().size(), 2U);
    EXPECT_EQ(stages->items()[0].find("stage")->as_int(), 1);
    EXPECT_EQ(stages->items()[0].find("accuracy")->as_int(), 80);
    EXPECT_EQ(stages->items()[1].find("stage")->as_int(), 2);
    EXPECT_EQ(stages->items()[1].find("variants")->items()[0].string_at("stimulus"), "screen");
    EXPECT_EQ(stages->items()[1].find("attempts")->as_int(), kDefaultAttempts);
}

TEST(ScenarioOps, GetScenarioChangesNothing) {
    ScenarioDraft d = two_stages();
    const OperationResult r = apply_operation(d, "get_scenario", Json{});
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.plan.empty());
    EXPECT_EQ(r.reply, scenario_json(d));
    EXPECT_EQ(d, two_stages());
}

TEST(ScenarioOps, SetName) {
    ScenarioDraft d = two_stages();
    OperationResult r = apply_operation(d, "set_name", args(R"({"name":"  Флик\n разминка "})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.name, "Флик разминка");
    EXPECT_EQ(r.plan, "Имя: Флик разминка");
    r = apply_operation(d, "set_name", args(R"({"name":"  "})"));
    EXPECT_FALSE(r.ok);
    EXPECT_EQ(error_of(r), "name is empty");
    EXPECT_TRUE(r.plan.empty());
    EXPECT_EQ(d.name, "Флик разминка");
    r = apply_operation(d, "set_name", args(R"({"name":5})"));
    EXPECT_EQ(error_of(r), "name is required");
}

TEST(ScenarioOps, SetDescription) {
    // Описание игрока (D-102): очищено и не длиннее kMaxDescription;
    // пустое — описание из опций.
    ScenarioDraft d = two_stages();
    OperationResult r =
        apply_operation(d, "set_description", args(R"({"description":"  Флик\n и цвет "})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.description, "Флик и цвет");
    EXPECT_EQ(r.plan, "Описание: Флик и цвет");
    EXPECT_EQ(r.reply.string_at("description"), "Флик и цвет");
    r = apply_operation(d, "set_description",
                        args(std::format(R"({{"description":"{}"}})", std::string(300, 'x'))));
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(d.description, std::string(kMaxDescription, 'x'));
    r = apply_operation(d, "set_description", args(R"({"description":""})"));
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(d.description.empty());
    EXPECT_EQ(r.plan, "Описание: из опций");
    r = apply_operation(d, "set_description", args(R"({"description":5})"));
    EXPECT_EQ(error_of(r), "description is required");
    EXPECT_EQ(d.name, "Разминка") << "имя и этапы — как были";
    EXPECT_EQ(d.stages, two_stages().stages);
}

TEST(ScenarioOps, AddStage) {
    ScenarioDraft d = two_stages();
    OperationResult r =
        apply_operation(d, "add_stage", args(R"({"options":{"size":30,"moving":true}})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    ASSERT_EQ(d.stages.size(), 3U);
    EXPECT_EQ(d.stages[2].variants.front().target_size, 30);
    EXPECT_TRUE(d.stages[2].variants.front().moving);
    EXPECT_EQ(r.reply.find("stage")->find("stage")->as_int(), 3);
    EXPECT_TRUE(r.plan.starts_with("Новый этап 3: ")) << r.plan;
    // Копия второго этапа — в начало.
    d.stages[1].pass_reaction_ms = 400;
    r = apply_operation(d, "add_stage", args(R"({"position":1,"copy_of":2})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    ASSERT_EQ(d.stages.size(), 4U);
    EXPECT_EQ(d.stages[0], d.stages[2]);
    EXPECT_EQ(d.stages[0].pass_reaction_ms, 400);
    // Неверные места и предел этапов.
    EXPECT_EQ(error_of(apply_operation(d, "add_stage", args(R"({"position":6})"))),
              "position must be an integer 1..5");
    EXPECT_EQ(error_of(apply_operation(d, "add_stage", args(R"({"copy_of":0})"))),
              "copy_of must be an integer 1..4");
    while (d.stages.size() < static_cast<std::size_t>(kMaxStages))
        ASSERT_TRUE(apply_operation(d, "add_stage", Json::object()).ok);
    r = apply_operation(d, "add_stage", Json::object());
    EXPECT_EQ(error_of(r), "at most 10 stages");
    EXPECT_EQ(d.stages.size(), static_cast<std::size_t>(kMaxStages));
}

TEST(ScenarioOps, AddStageBadOptionsChangesNothing) {
    ScenarioDraft d = two_stages();
    const OperationResult r =
        apply_operation(d, "add_stage", args(R"({"options":{"size":30,"size2":1}})"));
    EXPECT_FALSE(r.ok);
    EXPECT_TRUE(error_of(r).starts_with("unknown option size2; options: stimulus, "))
        << error_of(r);
    EXPECT_EQ(d, two_stages());
}

TEST(ScenarioOps, RemoveAndMoveStage) {
    ScenarioDraft d = two_stages();
    OperationResult r = apply_operation(d, "move_stage", args(R"({"stage":2,"to":1})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[0].variants.front().stimulus, Stimulus::Screen);
    EXPECT_EQ(r.plan, "Этап 2 — на место 1");
    // На то же место — без правки и без строки плана.
    r = apply_operation(d, "move_stage", args(R"({"stage":1,"to":1})"));
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.plan.empty());
    EXPECT_EQ(error_of(apply_operation(d, "move_stage", args(R"({"stage":1})"))), "to is required");
    r = apply_operation(d, "remove_stage", args(R"({"stage":1})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(r.plan, "Удалить этап 1");
    ASSERT_EQ(d.stages.size(), 1U);
    EXPECT_EQ(d.stages[0].variants.front().stimulus, Stimulus::Target);
    r = apply_operation(d, "remove_stage", args(R"({"stage":1})"));
    EXPECT_EQ(error_of(r), "the only stage cannot be removed");
    EXPECT_EQ(d.stages.size(), 1U);
    EXPECT_EQ(error_of(apply_operation(d, "remove_stage", args(R"({"stage":"1"})"))),
              "stage must be an integer 1..1");
}

TEST(ScenarioOps, AddAndRemoveVariant) {
    ScenarioDraft d = two_stages();
    d.stages[0].variants.front().target_size = 50;
    OperationResult r = apply_operation(d, "add_variant", args(R"({"stage":1})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    ASSERT_EQ(d.stages[0].variants.size(), 2U);
    EXPECT_EQ(d.stages[0].variants[1], MeasureOptions{});
    EXPECT_TRUE(r.plan.starts_with("Этап 1: новый вариант 2 — ")) << r.plan;
    r = apply_operation(d, "add_variant",
                        args(R"({"stage":1,"copy_of":1,"options":{"lifetime_ms":600}})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[0].variants[2].target_size, 50);
    EXPECT_EQ(d.stages[0].variants[2].lifetime_ms, 600);
    ASSERT_TRUE(apply_operation(d, "add_variant", args(R"({"stage":1})")).ok);
    EXPECT_EQ(error_of(apply_operation(d, "add_variant", args(R"({"stage":1})"))),
              "at most 4 variants");
    r = apply_operation(d, "remove_variant", args(R"({"stage":1,"variant":1})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(r.plan, "Этап 1: Удалить вариант 1");
    EXPECT_EQ(d.stages[0].variants.size(), 3U);
    EXPECT_EQ(d.stages[0].variants[0], MeasureOptions{});
    EXPECT_EQ(error_of(apply_operation(d, "remove_variant", args(R"({"stage":2,"variant":1})"))),
              "the only variant of a stage cannot be removed");
    EXPECT_EQ(error_of(apply_operation(d, "remove_variant", args(R"({"stage":2,"variant":2})"))),
              "variant must be an integer 1..1");
}

TEST(ScenarioOps, SetOptionsOneVariant) {
    ScenarioDraft d = two_stages();
    d.stages[0].variants.push_back(MeasureOptions{});
    const OperationResult r = apply_operation(
        d, "set_options",
        args(R"({"stage":1,"variant":2,"options":{"size":24,"appear":"full","bombs":0}})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    const MeasureOptions& v = d.stages[0].variants[1];
    EXPECT_EQ(v.target_size, 24);
    EXPECT_FALSE(v.grows);
    EXPECT_FALSE(v.bombs);
    EXPECT_EQ(d.stages[0].variants[0], MeasureOptions{});
    EXPECT_TRUE(r.plan.starts_with("Этап 1 · вариант 2: Размер цели — ")) << r.plan;
    EXPECT_EQ(r.reply.find("not_applied")->items().size(), 0U);
}

TEST(ScenarioOps, SetOptionsWholeStage) {
    ScenarioDraft d = two_stages();
    d.stages[0].variants.push_back(MeasureOptions{});
    const OperationResult r =
        apply_operation(d, "set_options", args(R"({"stage":1,"options":{"lifetime_ms":700}})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[0].variants[0].lifetime_ms, 700);
    EXPECT_EQ(d.stages[0].variants[1].lifetime_ms, 700);
    EXPECT_TRUE(r.plan.starts_with("Этап 1: ")) << r.plan;
}

TEST(ScenarioOps, SetOptionsNotApplied) {
    // Смена цвета: размер цели к замеру не относится — задан, но в ответе.
    ScenarioDraft d = two_stages();
    const OperationResult r = apply_operation(
        d, "set_options", args(R"({"stage":2,"options":{"size":30,"catch":true}})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[1].variants[0].target_size, 30);
    EXPECT_TRUE(d.stages[1].variants[0].catch_trials);
    EXPECT_EQ(write_json(*r.reply.find("not_applied")), R"(["size"])");
    // В плане — только то, что относится к замеру.
    EXPECT_EQ(r.plan.find(std::string(tr("Размер цели"))), std::string::npos) << r.plan;
    EXPECT_NE(r.plan.find(std::string(tr("Пустые пробы"))), std::string::npos) << r.plan;
}

TEST(ScenarioOps, SetOptionsRejectsAndChangesNothing) {
    ScenarioDraft d = two_stages();
    for (const auto& [text, error] :
         std::initializer_list<std::pair<std::string_view, std::string>>{
             {R"({"stage":1,"options":{"size":61}})", "size must be an integer 20..60"},
             {R"({"stage":1,"options":{"size":30.5}})", "size must be an integer 20..60"},
             {R"({"stage":1,"options":{"size":30,"stimulus":"color"}})",
              "stimulus must be one of: target, screen, peek, sound"},
             {R"({"stage":1,"options":{"bombs":"yes"}})", "bombs must be true or false"},
             {R"({"stage":1,"options":{"bombs":2}})", "bombs must be true or false"},
             {R"({"stage":1,"options":{}})", "options is empty"},
             {R"({"stage":1,"options":[1]})", "options must be an object"},
             {R"({"stage":1})", "options is required"},
             {R"({"stage":3,"options":{"size":30}})", "stage must be an integer 1..2"},
             {R"({"stage":1,"variant":2,"options":{"size":30}})",
              "variant must be an integer 1..1"},
         }) {
        const OperationResult r = apply_operation(d, "set_options", args(text));
        EXPECT_FALSE(r.ok) << text;
        EXPECT_EQ(error_of(r), error) << text;
        EXPECT_TRUE(r.plan.empty()) << text;
        EXPECT_EQ(d, two_stages()) << text;
    }
}

TEST(ScenarioOps, SetCondition) {
    ScenarioDraft d = two_stages();
    OperationResult r = apply_operation(
        d, "set_condition", args(R"({"stage":1,"accuracy":73,"reaction_ms":296,"attempts":5})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[0].pass_accuracy, 75);
    EXPECT_EQ(d.stages[0].pass_reaction_ms, 300);
    EXPECT_EQ(d.stages[0].attempts, 5);
    EXPECT_EQ(r.reply.find("stage")->find("accuracy")->as_int(), 75);
    EXPECT_EQ(r.plan,
              "Этап 1: Точность не ниже — 75 %; Медиана реакции не выше — 300 мс; "
              "Попыток, если условие не выполнено — 5");
    // В границах после округления; 0 — без условия.
    r = apply_operation(d, "set_condition", args(R"({"stage":1,"reaction_ms":1000})"));
    EXPECT_EQ(d.stages[0].pass_reaction_ms, 1000);
    r = apply_operation(d, "set_condition", args(R"({"stage":1,"reaction_ms":0,"accuracy":0})"));
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(d.stages[0].pass_reaction_ms, 0);
    EXPECT_EQ(d.stages[0].pass_accuracy, 0);
    EXPECT_EQ(r.plan, "Этап 1: Точность не ниже — нет; Медиана реакции не выше — нет");
    // Каждая правка этапа проходит проверку файла сценария.
    Stage checked = d.stages[0];
    EXPECT_EQ(reset_out_of_range(checked), 0);
    for (const auto& [text, error] :
         std::initializer_list<std::pair<std::string_view, std::string>>{
             {R"({"stage":1})", "set at least one of accuracy, reaction_ms, hold_pct, attempts"},
             {R"({"stage":1,"accuracy":101})", "accuracy must be an integer 0..100"},
             {R"({"stage":1,"reaction_ms":50})", "reaction_ms must be 0 or an integer 100..1000"},
             {R"({"stage":1,"reaction_ms":1001})", "reaction_ms must be 0 or an integer 100..1000"},
             {R"({"stage":1,"attempts":0})", "attempts must be an integer 1..10"},
             {R"({"stage":1,"hold_pct":101})", "hold_pct must be an integer 0..100"},
         }) {
        const ScenarioDraft before = d;
        EXPECT_EQ(error_of(apply_operation(d, "set_condition", args(text))), error) << text;
        EXPECT_EQ(d, before) << text;
    }
}

TEST(ScenarioOps, HoldConditionForStrafe) {
    // Удержание (D-106): у стрейфа — условие, у прочих — заметка модели.
    ScenarioDraft d = two_stages();
    OperationResult r = apply_operation(d, "set_condition", args(R"({"stage":1,"hold_pct":68})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[0].pass_hold, 70);
    EXPECT_EQ(r.reply.find("stage")->find("hold_pct")->as_int(), 70);
    EXPECT_EQ(r.plan, "Этап 1: Удержание не ниже — 70 %");
    EXPECT_EQ(r.reply.string_at("note"), "hold does not apply: no variant is strafe");
    d.stages[0].variants = {preset_options(13, {})};
    r = apply_operation(d, "set_condition", args(R"({"stage":1,"hold_pct":80})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(r.reply.find("note"), nullptr);
    r = apply_operation(d, "set_condition", args(R"({"stage":1,"reaction_ms":300})"));
    EXPECT_EQ(r.reply.string_at("note"), "reaction does not apply: all variants are strafe");
}

TEST(ScenarioOps, AccuracyNoteForHover) {
    ScenarioDraft d;
    d.stages[0].variants[0].action = Action::Hover;
    const OperationResult r =
        apply_operation(d, "set_condition", args(R"({"stage":1,"accuracy":80})"));
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.reply.string_at("note"), "accuracy does not apply: all variants use hover");
}

TEST(ScenarioOps, UnknownOperationAndBadArguments) {
    ScenarioDraft d = two_stages();
    EXPECT_EQ(error_of(apply_operation(d, "delete_all", Json::object())),
              "unknown operation delete_all");
    EXPECT_EQ(error_of(apply_operation(d, "set_name", Json::array())),
              "arguments must be an object");
    EXPECT_EQ(d, two_stages());
}

TEST(ScenarioOps, EditCollectsPlan) {
    ScenarioEdit edit(two_stages());
    EXPECT_FALSE(edit.changed());
    EXPECT_TRUE(edit.apply("get_scenario", Json{}).ok);
    EXPECT_TRUE(edit.apply("set_name", args(R"({"name":"Новое"})")).ok);
    EXPECT_FALSE(edit.apply("remove_stage", args(R"({"stage":9})")).ok);
    EXPECT_TRUE(edit.apply("remove_stage", args(R"({"stage":2})")).ok);
    EXPECT_EQ(edit.plan(), (std::vector<std::string>{"Имя: Новое", "Удалить этап 2"}));
    EXPECT_TRUE(edit.changed());
    EXPECT_EQ(edit.base(), two_stages());
    EXPECT_EQ(edit.draft().name, "Новое");
    EXPECT_EQ(edit.draft().stages.size(), 1U);
    // Правка туда и обратно — черновик как исходный.
    ScenarioEdit back(two_stages());
    EXPECT_TRUE(back.apply("move_stage", args(R"({"stage":1,"to":2})")).ok);
    EXPECT_TRUE(back.apply("move_stage", args(R"({"stage":1,"to":2})")).ok);
    EXPECT_FALSE(back.changed());
    EXPECT_EQ(back.plan().size(), 2U);
}

TEST(ScenarioOps, SetAdaptation) {
    // «Усложнять» (D-100): опция, края словами или числами, ступени; этапу
    // без условия — условие по умолчанию.
    ScenarioDraft d = two_stages();
    OperationResult r = apply_operation(
        d, "set_adaptation",
        args(R"({"stage":1,"option":"lifetime_ms","easy":"1200","hard":400,"steps":5})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[0].adapt,
              (Adaptation{.option = AdaptOption::Lifetime, .easy = 1200, .hard = 400, .steps = 5}));
    EXPECT_EQ(d.stages[0].pass_accuracy, kAdaptAccuracy);
    EXPECT_NE(r.reply.find("note"), nullptr);
    EXPECT_TRUE(r.plan.starts_with("Этап 1: Усложнять — ")) << r.plan;
    EXPECT_TRUE(r.plan.ends_with(", ступеней 5")) << r.plan;
    // Правило видно модели в сценарии.
    const Json* adaptation = r.reply.find("stage")->find("adaptation");
    ASSERT_NE(adaptation, nullptr);
    EXPECT_EQ(adaptation->string_at("easy"), "1200");
    // Без краёв — от значения варианта к трудному краю.
    r = apply_operation(d, "set_adaptation", args(R"({"stage":1,"option":"size"})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d.stages[0].adapt.hard, kMinTargetSize);
    // Снять.
    r = apply_operation(d, "set_adaptation", args(R"({"stage":1,"option":"none"})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_FALSE(d.stages[0].adapt.active());
    EXPECT_EQ(r.plan, "Этап 1: Усложнять — нет");
}

TEST(ScenarioOps, SetAdaptationRejects) {
    ScenarioDraft d = two_stages();
    const ScenarioDraft before = d;
    const auto error = [&d](std::string_view text) {
        return error_of(apply_operation(d, "set_adaptation", args(text)));
    };
    EXPECT_FALSE(error(R"({"stage":1,"option":"stimulus"})").empty());
    // Цели на поле нет у смены цвета (второй этап).
    EXPECT_EQ(error(R"({"stage":2,"option":"size"})"),
              "size does not apply to the variants of this stage");
    EXPECT_EQ(error(R"({"stage":1,"option":"range","easy":"any"})"),
              "range does not apply to the variants of this stage");
    EXPECT_EQ(error(R"({"stage":1,"option":"size","easy":"big"})"),
              "easy and hard must be values of the option");
    EXPECT_EQ(error(R"({"stage":1,"option":"size","easy":30,"hard":30})"),
              "easy and hard must differ");
    EXPECT_EQ(d, before);
}

TEST(ScenarioOps, MarkConfidenceIsPlanLineOnly) {
    ScenarioDraft d = two_stages();
    d.stages[0].variants.push_back(MeasureOptions{});
    const ScenarioDraft before = d;
    const OperationResult r =
        apply_operation(d, "mark_confidence",
                        args(R"({"stage":1,"variant":2,"option":"size","confidence":"estimated",)"
                             R"("note":"  враг занимает\nпол-экрана  "})"));
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_EQ(d, before);
    EXPECT_EQ(r.reply.string_at("option"), "size");
    EXPECT_EQ(r.reply.find("value")->as_int(), MeasureOptions{}.target_size);
    // Значение — как в плане set_options, пометка — словом игрока, пояснение
    // — без перевода строки и пробелов по краям.
    EXPECT_TRUE(r.plan.starts_with("Этап 1 · вариант 2: Размер цели — ")) << r.plan;
    EXPECT_TRUE(r.plan.ends_with(" · оценено: враг занимаетпол-экрана")) << r.plan;
    // Без варианта — первый; без пояснения — без двоеточия.
    const OperationResult first = apply_operation(
        d, "mark_confidence", args(R"({"stage":2,"option":"stimulus","confidence":"confirmed"})"));
    ASSERT_TRUE(first.ok) << error_of(first);
    EXPECT_TRUE(first.plan.starts_with("Этап 2: ")) << first.plan;
    EXPECT_TRUE(first.plan.ends_with(" · подтверждено")) << first.plan;
}

TEST(ScenarioOps, MarkConfidenceRejects) {
    ScenarioDraft d = two_stages();
    const auto error = [&d](std::string_view text) {
        return error_of(apply_operation(d, "mark_confidence", args(text)));
    };
    EXPECT_EQ(error(R"({"stage":1,"option":"speed","confidence":"unknown"})"),
              "option must be an option key");
    // У цели на поле нет дальности двора.
    EXPECT_EQ(error(R"({"stage":1,"option":"range","confidence":"unknown"})"),
              "range does not apply to this measurement");
    EXPECT_EQ(error(R"({"stage":1,"option":"size","confidence":"sure"})"),
              "confidence must be confirmed, estimated or unknown");
    EXPECT_FALSE(error(R"({"stage":3,"option":"size","confidence":"unknown"})").empty());
    EXPECT_FALSE(
        error(R"({"stage":1,"variant":2,"option":"size","confidence":"unknown"})").empty());
    // Пояснение — не длиннее kMaxConfidenceNote знаков.
    Json long_note = args(R"({"stage":1,"option":"size","confidence":"unknown"})");
    std::string text;
    for (int i = 0; i < kMaxConfidenceNote + 40; ++i)
        text += "ж";
    long_note.set("note", Json::string(text));
    const OperationResult r = apply_operation(d, "mark_confidence", long_note);
    ASSERT_TRUE(r.ok) << error_of(r);
    EXPECT_TRUE(
        r.plan.ends_with(": " + text.substr(0, 2 * static_cast<std::size_t>(kMaxConfidenceNote))))
        << r.plan;
    EXPECT_EQ(utf8_length(r.plan.substr(r.plan.rfind(": ") + 2)), kMaxConfidenceNote);
}

TEST(ScenarioOps, VideoRulesAskForMarks) {
    EXPECT_NE(video_instructions().find("mark_confidence"), std::string::npos);
    EXPECT_NE(video_instructions().find("peek"), std::string::npos);
}

TEST(ScenarioOps, PlanInEnglish) {
    set_lang(Lang::En);
    ScenarioDraft d = two_stages();
    const OperationResult r =
        apply_operation(d, "set_condition", args(R"({"stage":2,"attempts":4})"));
    set_lang(Lang::Ru);
    EXPECT_EQ(r.plan, "Stage 2: Attempts if the condition fails — 4");
}

TEST(ScenarioOps, Versions) {
    ScenarioVersions versions;
    EXPECT_FALSE(versions.undo().has_value());
    for (int i = 0; i < kMaxVersions + 3; ++i) {
        ScenarioDraft d;
        d.name = std::to_string(i);
        versions.push(d);
    }
    EXPECT_EQ(versions.count(), static_cast<std::size_t>(kMaxVersions));
    const std::optional<ScenarioDraft> last = versions.undo();
    EXPECT_EQ(last.value_or(ScenarioDraft{}).name, std::to_string(kMaxVersions + 2));
    EXPECT_EQ(versions.count(), static_cast<std::size_t>(kMaxVersions - 1));
    std::optional<ScenarioDraft> oldest;
    while (const std::optional<ScenarioDraft> v = versions.undo())
        oldest = v;
    // Самые старые забыты.
    EXPECT_EQ(oldest.value_or(ScenarioDraft{}).name, "3");
}

}  // namespace
}  // namespace aim::core
