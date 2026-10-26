#pragma once

// Сценарии меню (D-65): список игрока — встроенные и свои, у каждого имя и
// все опции замера (D-37). Список — в профиле (core/profile.h, файл —
// core/profile_file.h); рекорды и реплеи — по параметрам (D-38, D-39), имя
// — только подпись.

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/adaptive.h"
#include "core/measure.h"

namespace aim::core {

/// Сценариев в списке — не больше.
inline constexpr int kMaxScenarios = 100;
/// Имя сценария — не длиннее, знаков.
inline constexpr int kMaxScenarioName = 40;
/// Реплеев последних замеров у сценария хранится — по умолчанию и не
/// больше (D-87, D-95: «Хранить последних» на странице сценария).
inline constexpr int kDefaultReplayKeep = 20;
inline constexpr int kMaxReplayKeep = 100;
/// Шаг «−»/«+» у «Хранить последних».
inline constexpr int kReplayKeepStep = 5;
/// Номер сценария — не больше: каталог с таким именем короткий.
inline constexpr int kMaxScenarioId = 999'999;
/// Имя «Своего набора» прежних профилей в списке и замера, параметров
/// которого в списке нет (D-65).
inline constexpr std::string_view kCustomScenarioName = "Свой сценарий";

// ---- Этапы сценария (D-97) ----

/// Этапов в сценарии и вариантов в этапе — не больше.
inline constexpr int kMaxStages = 10;
inline constexpr int kMaxVariants = 4;
/// Попыток этапа с условием: границы и по умолчанию.
inline constexpr int kMinAttempts = 1;
inline constexpr int kMaxAttempts = 10;
inline constexpr int kDefaultAttempts = 3;
/// Условие точности: 0 — без условия, иначе до 100 % шагом.
inline constexpr int kMaxPassAccuracy = 100;
inline constexpr int kPassAccuracyStep = 5;
/// Условие медианы чистой реакции: 0 — без условия, иначе в границах
/// шагом, мс.
inline constexpr int kMinPassReactionMs = 100;
inline constexpr int kMaxPassReactionMs = 1000;
inline constexpr int kPassReactionStepMs = 10;
/// Медиана, с которой условие включается «+» в редакторе.
inline constexpr int kDefaultPassReactionMs = 300;
/// Условие удержания прицела у стрейфа (D-106): 0 — без условия, иначе до
/// 100 % шагом, как точность.
inline constexpr int kMaxPassHold = 100;
inline constexpr int kPassHoldStep = 5;

/// Этап: варианты опций замера — один из них случайно при каждом начале,
/// и условие перехода: не выполнено — повтор, пока есть попытки.
struct Stage {
    std::vector<MeasureOptions> variants{MeasureOptions{}};
    int pass_accuracy = 0;  ///< точность не ниже, %; 0 — без условия
    int pass_reaction_ms = 0;  ///< медиана чистой реакции не выше, мс; 0 — без условия
    int pass_hold = 0;  ///< удержание прицела не ниже, % (D-106); 0 — без условия
    int attempts = kDefaultAttempts;
    Adaptation adapt;  ///< «Усложнять» (D-100); нет — ступеней нет

    friend bool operator==(const Stage&, const Stage&) = default;
};

/// Условие точности относится к варианту: у наведения и стрейфа его нет
/// (D-97, D-106).
bool accuracy_applies(const MeasureOptions& options);
/// Условие медианы реакции — у всех, кроме стрейфа: реакций у него нет
/// (D-106).
bool reaction_applies(const MeasureOptions& options);
/// Условие удержания — только у стрейфа (D-106).
bool hold_applies(const MeasureOptions& options);
/// Хоть одно условие этапа stage относится к варианту options: по нему
/// судится замер этого варианта.
bool judged(const Stage& stage, const MeasureOptions& options);
/// У этапа есть условие перехода, которое хоть к одному варианту относится.
bool has_condition(const Stage& stage);
/// Этапу без условия — условие по умолчанию для «Усложнять» (D-100,
/// D-106): точность kAdaptAccuracy, если она относится хоть к одному
/// варианту, иначе удержание kAdaptHold у стрейфа, иначе медиана
/// kAdaptReactionMs. С условием — как есть.
void set_default_condition(Stage& stage);
/// Этап к сути: варианты — normalized; условие, которое ни к одному
/// варианту не относится, — 0; попытки без условия — по умолчанию.
/// Одинаковые по сути этапы дают один ключ сценария.
Stage normalized_stage(const Stage& stage);
/// Этап в границах: вариантов 1…kMaxVariants (лишние — вон, нет — один по
/// умолчанию), опции вариантов, условие и попытки — в границах, вне —
/// по умолчанию. Возвращает, сколько сброшено.
int reset_out_of_range(Stage& stage);
/// Этап с одним вариантом options, без условия.
Stage stage_of(const MeasureOptions& options);

/// Строки вида «Переход» в редакторе этапов (D-97): условие и попытки —
/// «−»/«+», сдвиг этапа — «◀»/«▶», удаление этапа и варианта — щелчок.
enum class StageRow : std::uint8_t {
    Accuracy,
    Reaction,
    Hold,  ///< удержание у стрейфа (D-106)
    Attempts,
    Adapt,      ///< «Усложнять» (D-100): опция — щелчком по строке
    AdaptEasy,  ///< значение лёгкой ступени
    AdaptHard,  ///< трудной
    AdaptSteps,  ///< ступеней
    Move,
    DeleteStage,
    DeleteVariant
};
inline constexpr int kStageRows = 11;
/// Шаг строки row этапа stage на delta ступеней: точность 0 (без условия)…
/// 100 % шагом kPassAccuracyStep, удержание — так же шагом kPassHoldStep;
/// медиана — 0, затем kMinPassReactionMs…
/// kMaxPassReactionMs шагом kPassReactionStepMs, «+» с 0 —
/// kDefaultPassReactionMs, «−» с меньшей — 0; попытки
/// kMinAttempts…kMaxAttempts. Прочие строки не шагают.
void step_stage(Stage& stage, StageRow row, int delta);
/// Подпись строки row этапа и её значение для игрока у варианта shown —
/// строки условия, попыток и «Усложнять» (у сдвига и удаления подпись —
/// с номером, её пишет редактор).
std::string_view stage_label(StageRow row);
std::string stage_value(const Stage& stage, const MeasureOptions& shown, StageRow row);
/// «Усложнять» (D-100) опцией option у варианта shown; пусто — без
/// правила. Новое правило — от значения варианта к трудному краю; этапу
/// без условия — условие по умолчанию (set_default_condition).
void set_adaptation(Stage& stage, std::optional<AdaptOption> option, const MeasureOptions& shown);
/// «Усложнять» — следующая опция, которую можно усложнять у варианта
/// shown; после последней — без правила (set_adaptation).
void cycle_adaptation(Stage& stage, const MeasureOptions& shown);
/// Составной сценарий: больше одного этапа или варианта либо условие —
/// ход этапов и итог сценария; иначе — простой: замер, как прежде (D-97).
bool composite(std::span<const Stage> stages);

// ---- Что сценарий говорит о себе (D-102) ----

/// Сложность — метка игрока: нет или одна из четырёх.
enum class Difficulty : std::uint8_t { None, Easy, Medium, Hard, Expert };
inline constexpr int kDifficulties = 5;
/// Описание, метка и автор — не длиннее, знаков; меток — не больше.
inline constexpr int kMaxDescription = 200;
inline constexpr int kMaxTags = 5;
inline constexpr int kMaxTagChars = 20;
inline constexpr int kMaxAuthor = 40;

/// Описание игрока (пусто — описание из опций), сложность, метки, версия
/// (растёт при записи новых этапов) и автор (пусто — не указан).
struct ScenarioAbout {
    std::string description;
    Difficulty difficulty = Difficulty::None;
    std::vector<std::string> tags;
    int version = 1;
    std::string author;

    friend bool operator==(const ScenarioAbout&, const ScenarioAbout&) = default;
};

/// Сложность словом в файле («easy»…; нет — «none») и обратно.
std::string_view difficulty_word(Difficulty d);
std::optional<Difficulty> parse_difficulty(std::string_view word);
/// Сложность для игрока: «лёгкая»…; нет — «не задана».
std::string_view difficulty_name(Difficulty d);
/// Следующая по кругу: нет → лёгкая → … → эксперт → нет.
Difficulty next_difficulty(Difficulty d);
/// Сложность встроенного сценария preset по умолчанию (D-102).
Difficulty builtin_difficulty(int preset);
/// Метки из ввода через запятую: каждая — clean_text до kMaxTagChars, без
/// пустых и повторов (без учёта регистра латиницы), не больше kMaxTags.
std::vector<std::string> parse_tags(std::string_view text);
/// Метки через запятую — для поля ввода и файла.
std::string tags_text(const std::vector<std::string>& tags);
/// Всё о сценарии в границах: тексты очищены и обрезаны, метки — как
/// parse_tags, версия не меньше 1. Возвращает, сколько исправлено.
int reset_out_of_range(ScenarioAbout& about);

struct Scenario {
    /// Имя, как ввёл игрок; у встроенного, пока его не переименовали, —
    /// имя набора kPresets (показывается на языке интерфейса).
    std::string name;
    /// Этапы по порядку (D-97), хотя бы один; нынешний сценарий — один этап
    /// с одним вариантом без условия.
    std::vector<Stage> stages{Stage{}};
    /// Встроенный: номер записи каталога (core/catalog.h, D-105) — в
    /// kPresets или программы; по нему каталог знает, что уже в списке.
    /// Правка опций и имени его не снимает.
    std::optional<int> builtin;
    /// Постоянный номер в профиле (D-87): каталог его реплеев; не меняется
    /// при переименовании и перестановке. 0 — ещё не выдан (number_scenarios).
    int id = 0;
    /// Реплеев последних замеров хранить, 0…kMaxReplayKeep.
    int keep = kDefaultReplayKeep;
    /// Ступени игрока по этапам (D-100) — из профиля; у этапа без правила
    /// «Усложнять» и без записи — пусто.
    std::vector<AdaptState> adapt;
    /// Описание, сложность, метки, версия и автор (D-102) — из его файла.
    ScenarioAbout about;

    friend bool operator==(const Scenario&, const Scenario&) = default;
};

/// Фильтр списка меню (D-102): все сценарии, одна сложность или одна метка.
struct ListFilter {
    enum class Kind : std::uint8_t { All, Difficulty, Tag };
    Kind kind = Kind::All;
    Difficulty difficulty = Difficulty::None;
    std::string tag;

    friend bool operator==(const ListFilter&, const ListFilter&) = default;
};
/// Фильтры по кругу: «Все», затем сложности, что есть в списке (лёгкая …
/// эксперт), затем метки в порядке первой встречи — без повторов без учёта
/// регистра латиницы.
std::vector<ListFilter> list_filters(const std::vector<Scenario>& list);
/// Сценарий подходит фильтру: его сложность или одна из его меток.
bool fits_filter(const Scenario& s, const ListFilter& filter);
/// Фильтр, который действует: есть среди list_filters — он, нет (метку
/// убрали, сценарий удалили) — «Все».
ListFilter live_filter(const std::vector<Scenario>& list, const ListFilter& filter);
/// Следующий за действующим по кругу; после последнего — «Все».
ListFilter next_filter(const std::vector<Scenario>& list, const ListFilter& filter);

/// У этапов есть правило «Усложнять» (D-100): рекорда сценария нет —
/// прохождения на разных ступенях не сравнить.
bool has_adaptation(std::span<const Stage> stages);
/// Ступень игрока на этапе stage (с 0) к его правилу: записи нет —
/// первая (adapt_sync).
AdaptState adapt_state(const Scenario& s, int stage);
/// Ступень этапа stage — в сценарий: список растёт до него.
void set_adapt_state(Scenario& s, int stage, AdaptState state);

/// Главный набор сценария — первый вариант первого этапа: превью, цвет
/// строки, описание и страница простого сценария.
const MeasureOptions& main_options(const Scenario& s);
MeasureOptions& main_options(Scenario& s);
/// Наборы параметров сценария — варианты всех этапов по порядку, без
/// повторов по ключу набора (страница, реплеи рекорда, D-95, D-97); у
/// этапа с «Усложнять» — на ступени игрока (D-100).
std::vector<MeasureOptions> scenario_sets(const Scenario& s);
/// Все наборы, которые сценарий может сыграть: у этапа с «Усложнять» — и
/// на каждой его ступени (D-100).
std::vector<MeasureOptions> played_sets(const Scenario& s);
/// Сценарий играет набор options: он — вариант одного из этапов, у этапа
/// с «Усложнять» — на любой ступени.
bool plays_set(const Scenario& s, const MeasureOptions& options);
/// Где набор options в сценарии впервые: этап и вариант (с 0); не играет —
/// пусто.
struct SetPlace {
    int stage = 0;
    int variant = 0;
};
std::optional<SetPlace> set_place(const Scenario& s, const MeasureOptions& options);

/// Встроенный сценарий index: опции набора с общими настройками settings —
/// по умолчанию или прежнего профиля (D-65: они переходят во встроенные).
Scenario builtin_scenario(int index, const PresetSettings& settings = {});
/// Все встроенные по порядку kPresets, с номерами 1, 2, 3…
std::vector<Scenario> builtin_scenarios(const PresetSettings& settings = {});
/// Номера сценариям без номера и с повтором (D-87): следующий после
/// наибольшего; номер у остальных не меняется. Прежний профиль без номеров
/// получает их по порядку.
void number_scenarios(std::vector<Scenario>& list);
/// Встроенных, которых в списке нет: их добавляет каталог (D-105).
int missing_builtins(const std::vector<Scenario>& list);

/// Имя сценария для игрока: имя встроенного, программы каталога (D-105)
/// или kCustomScenarioName — на языке интерфейса (в файле — по-русски),
/// иначе — как ввёл игрок.
std::string scenario_title(const Scenario& s);
/// Описание сценария под плашкой: у встроенного того же вида, что его
/// набор, — описание набора; у составного — этапы по видам; иначе —
/// опции.
std::string scenario_description(const Scenario& s);
/// Имя замера с опциями options в рекордах, истории и итоге: сценарий
/// списка, который играет этот набор (plays_set); нет такого —
/// kCustomScenarioName.
std::string run_title(const std::vector<Scenario>& list, const MeasureOptions& options);

/// Имя из ввода: без управляющих знаков, без пробелов по краям, не длиннее
/// kMaxScenarioName знаков UTF-8.
std::string clean_name(std::string_view name);
/// Текст без управляющих знаков и пробелов по краям, не длиннее max_chars
/// знаков UTF-8 (пробелы слева в счёт не идут).
std::string clean_text(std::string_view text, int max_chars);
/// Имя, которого в списке нет: base, затем «base 2», «base 3»… Сценарий
/// skip не в счёт: его же имя — не повтор.
std::string unique_name(const std::vector<Scenario>& list, std::string_view base, int skip = -1);
/// Поле field после ввода text: без управляющих знаков, не длиннее
/// max_chars знаков UTF-8.
std::string append_text(std::string_view field, std::string_view text, int max_chars);
/// Поле имени после ввода text: без управляющих знаков, не длиннее
/// kMaxScenarioName знаков; пробелы — как набраны (края обрежет clean_name).
std::string append_name(std::string_view name, std::string_view text);
/// Знаков UTF-8 в строке.
int utf8_length(std::string_view s);
/// Строка без последнего знака UTF-8 (Backspace в поле имени).
std::string drop_last_char(std::string_view s);

}  // namespace aim::core
