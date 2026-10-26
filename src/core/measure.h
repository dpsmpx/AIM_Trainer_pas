#pragma once

// Замер реакции — набор опций конструктора вместо режимов (D-37). Одно
// место для правил цели, готовых наборов, ключа набора в файлах (рекорд и
// среднее — по нему, D-38) и подписи параметров для игрока.

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/screen.h"
#include "core/time.h"

namespace aim::core {

/// Что меняется на экране: цель на поле, цвет всего окна или противник
/// в 3D-сцене (D-58); или звучит тон (D-85).
enum class Stimulus : std::uint8_t { Target, Screen, Peek, Sound };
/// Стимул — сигнал без цели после паузы: смена цвета или звук.
constexpr bool is_signal(Stimulus s) {
    return s == Stimulus::Screen || s == Stimulus::Sound;
}
/// Как берётся цель: щелчком или наведением (удержанием курсора).
enum class Action : std::uint8_t { Click, Hover };
/// Когда замер кончается: по жизням или по времени.
enum class Ending : std::uint8_t { Lives, Time };
/// Какими кнопками берутся цели: только ЛКМ или по цвету цели — двумя
/// кнопками (ЛКМ, ПКМ) или четырьмя (ещё кнопки 4 и 5, D-55).
enum class Buttons : std::uint8_t { Left, Two, Four };
/// Сцена 3D-замера (D-61): стена с проходом (выглядывание, D-58),
/// площадка с ящиками на разной дальности, стена с двумя проходами (D-66)
/// круг — ящики вокруг игрока, противник выходит вне поля зрения, или
/// здание — противник выглядывает из окна любого из трёх этажей (D-103).
enum class Arena : std::uint8_t { Doorway, Yard, Doors, Ring, Facade };
/// Дальность противника на площадке (D-61): любая, близко 5–15 м, средне
/// 15–30 м, далеко 30–50 м.
enum class Range : std::uint8_t { Any, Near, Mid, Far };
/// Перебежка на площадке (D-66): нет — противник выходит из-за ящика;
/// иначе перебегает от ящика к ящику шагом, бегом или с ножом.
enum class Dash : std::uint8_t { None, Walk, Run, Knife };
/// Стрейф на площадке (D-103): нет — противник выходит и стоит; иначе
/// бегает поперёк взгляда шагом (2,5 м/с) или бегом (5 м/с), меняя
/// направление; мера — доля удержания прицела на нём.
enum class Strafe : std::uint8_t { None, Walk, Run };

// Границы опций — конструктор и разбор файла.
inline constexpr int kMinTargetSize = 20;
inline constexpr int kMaxTargetSize = 60;
inline constexpr int kTargetSizeStep = 2;
inline constexpr int kMinLifetimeMs = 300;
inline constexpr int kMaxLifetimeMs = 5000;
inline constexpr int kLifetimeStepMs = 100;
inline constexpr int kMinLives = 1;
inline constexpr int kMaxLives = 30;
inline constexpr int kMinDurationS = 10;
inline constexpr int kMaxDurationS = 300;
inline constexpr int kDurationStepS = 10;
/// Целей на поле сразу (D-56).
inline constexpr int kMinTargets = 1;
inline constexpr int kMaxTargets = 5;
/// Противников 3D сразу — не больше (D-61; с волной D-103 — четыре).
inline constexpr int kMaxEnemies = 4;

/// Замер на цвет: пауза до смены цвета — случайная, в этих границах.
inline constexpr Nanoseconds kScreenMinDelay = ms(1000);
inline constexpr Nanoseconds kScreenMaxDelay = ms(3000);
/// Пустые пробы (D-83): доля проб без сигнала и окно после несостоявшегося
/// сигнала — щелчок в нём «в пустой пробе»; затем новая проба.
inline constexpr double kCatchShare = 0.1;
inline constexpr Nanoseconds kCatchWindow = ms(1500);
/// Подсказка (D-86): рамка за kCueMinLead…kCueMaxLead до сигнала; доля
/// ложных — сигнала за ними нет, после окна kCatchWindow — новая проба.
inline constexpr Nanoseconds kCueMinLead = ms(500);
inline constexpr Nanoseconds kCueMaxLead = ms(1000);
inline constexpr double kCueFalseShare = 0.2;

struct MeasureOptions {
    Stimulus stimulus = Stimulus::Target;
    Action action = Action::Click;
    /// По цвету: синие — ЛКМ, красные — ПКМ, зелёные — кнопка 4, жёлтые —
    /// кнопка 5 (D-55).
    Buttons buttons = Buttons::Left;
    bool moving = false;  ///< цель движется и отскакивает от краёв
    bool grows = true;  ///< растёт и сжимается; иначе сразу полного размера
    bool bombs = true;       ///< бывают бомбы
    int target_size = 40;    ///< пик радиуса при масштабе 1, px
    int lifetime_ms = 1000;  ///< жизнь цели, мс
    Ending ending = Ending::Lives;
    int lives = 15;
    int duration_s = 60;
    int targets = 1;  ///< целей на поле сразу (D-56); у 3D — противников, до 4 (D-61, D-103)
    bool speedup = false;  ///< ускорение по попаданиям, только по жизням (D-57)
    Arena arena = Arena::Doorway;  ///< сцена 3D (D-61)
    Range range = Range::Any;      ///< дальность на площадке (D-61)
    Dash dash = Dash::None;        ///< перебежка на площадке (D-66)
    bool walking = true;           ///< ходьба WASD в 3D (D-60)
    /// 3D: префайр (D-67) — место выхода известно заранее, метка на краю
    /// укрытия; мера — и угол наведения в момент показа.
    bool prefire = false;
    bool catch_trials = false;  ///< пустые пробы у смены цвета (D-83)
    bool cue = false;  ///< подсказка перед сменой цвета; у 3D — признаки перед выходом (D-86)
    /// Кнопки у смены цвета (D-84): «любая» (Left) или по цвету сигнала, как
    /// у целей. Своё поле, а не buttons: у сценариев игрока со сменой цвета
    /// в buttons может лежать скрытое прежнее значение.
    Buttons choice = Buttons::Left;
    /// 3D на площадке: волной (D-103) — все противники выходят разом, мера —
    /// время на противника.
    bool wave = false;
    /// 3D на площадке: стрейф (D-103) — противник бегает поперёк взгляда;
    /// мера — доля удержания прицела на нём.
    Strafe strafe = Strafe::None;

    friend bool operator==(const MeasureOptions&, const MeasureOptions&) = default;
};

/// Опции в границах, а те, что к замеру не относятся, — по умолчанию:
/// одинаковые по сути замеры дают один набор. Смена цвета — без цели и её
/// опций; выглядывание — только движение, жизнь цели (сколько противник на
/// виду), окончание и ускорение; наведение — без кнопок и бомб; окончание
/// по жизням — без времени, по времени — без жизней и ускорения; пустые пробы,
/// выбор кнопки — только у смены цвета, подсказка — у смены цвета, у 3D —
/// признаки перед выходом (D-86), префайр — только у 3D,
/// перебежка — только на площадке, у неё нет движения и жизни цели: бег
/// сам задаёт, сколько противник на виду; волна (D-103) — на площадке без
/// перебежки, без префайра и признаков; у круга (D-103) нет префайра и
/// признаков — шаги перед выходом у него всегда.
MeasureOptions normalized(const MeasureOptions& options);

/// Ключ набора: одна строка из нормализованных опций — рекорд и среднее
/// считаются по ней (D-38). Число целей больше одной и ускорение — в конце
/// ключа, только когда заданы: ключи прежних наборов не меняются (D-56,
/// D-57); так же пустые пробы (D-83), подсказка (D-86), выбор кнопки (D-84),
/// префайр (D-67), перебежка (D-66) и волна (D-103).
std::string options_key(const MeasureOptions& options);

/// Параметры замера для игрока, по одному на строку: «Стимул: цель», …
/// Только те, что относятся к замеру.
std::vector<std::string> describe(const MeasureOptions& options);
/// Те же параметры коротко, в одну строку.
std::string describe_short(const MeasureOptions& options);

/// Готовый набор конструктора.
struct Preset {
    std::string_view name;
    std::string_view description;
    MeasureOptions options;
    /// Время жизни цели — доля общей настройки (D-21): 1 — как есть.
    double lifetime_factor = 1.0;
};

inline constexpr int kPresetCount = 15;
/// Наборы по порядку списка: первым — замер на цвет (D-37).
extern const std::array<Preset, kPresetCount> kPresets;

/// Общие размер, жизнь цели, жизни и окончание наборов: по умолчанию — у
/// встроенных сценариев, из прежнего профиля — при переходе его в список
/// сценариев (D-65).
struct PresetSettings {
    int target_size = 40;
    int lifetime_ms = 1000;
    int lives = 15;
    Ending ending = Ending::Lives;
};

/// Опции набора index с общими настройками settings.
MeasureOptions preset_options(int index, const PresetSettings& settings);
/// Набор, к которому относится замер (по стимулу, действию, кнопкам,
/// движению, появлению, бомбам, одной цели и без ускорения); не набор —
/// пусто.
std::optional<int> preset_index(const MeasureOptions& options);
/// Набор того же вида, а не того — ближайший по главной опции: смена цвета,
/// 3D, наведение, кнопки по цвету, сразу полная цель; иначе «Классика».
/// Цвет строки сценария и превью на плашке (D-65).
int preset_like(const MeasureOptions& options);
/// Основа стимула (D-92): заготовка, от которой считаются отличия прочих
/// заготовок того же стимула — «Реакция на цвет», «Классика»,
/// «Выглядывание», «Реакция на звук».
int preset_base(Stimulus stimulus);
/// Заготовки редактора (D-92): опции суммы отмеченных marks по порядку
/// отметки — первая целиком, каждая следующая — чем она отличается от
/// основы своего стимула; общие настройки — по умолчанию, как у
/// встроенных. Отметок нет — пусто.
std::optional<MeasureOptions> preset_sum(std::span<const int> marks);
/// Заготовку index можно отметить вместе с marks: стимул тот же, её
/// отличия от основы не спорят с отличиями отмеченных и в сумме
/// действуют. Отмеченная и любая при пустых marks — можно.
bool preset_fits(std::span<const int> marks, int index);

// ---- Конструктор опций в редакторе сценария (D-37, D-65) ----

/// Строки конструктора по порядку.
enum class OptionRow : std::uint8_t {
    Stimulus,  ///< цель, смена цвета окна или 3D
    Arena,     ///< 3D: проход или площадка (D-61)
    Range,     ///< 3D на площадке: дальность (D-61)
    Dash,  ///< 3D на площадке: противник — выходит, волной, стрейфом (D-103) или перебегает (D-66)
    Action,   ///< щелчок или наведение
    Buttons,  ///< ЛКМ или по цвету цели; у смены цвета — любая или по цвету (D-84)
    Moving,
    Appear,  ///< рост и сжатие или сразу полная
    Bombs,
    Size,
    Lifetime,
    Targets,  ///< целей сразу (D-56); у 3D — противников
    Walking,  ///< 3D: ходьба WASD (D-60)
    Prefire,  ///< 3D: префайр — метка места выхода (D-67)
    Catch,    ///< смена цвета: пустые пробы (D-83)
    Cue,  ///< смена цвета: подсказка; 3D: признаки перед выходом (D-86)
    Ending,   ///< по жизням или по времени
    Amount,   ///< жизни или секунды — по окончанию
    Speedup,  ///< ускорение по попаданиям (D-57)
};
inline constexpr int kOptionRows = 19;
/// Строк конструктора на экране — не больше: видны только те, что
/// относятся к замеру (shown_rows).
inline constexpr int kShownRowsMax = 13;

/// Строка влияет на замер (как в normalized): у смены цвета нет цели и её
/// опций, у наведения — кнопок и бомб, у окончания по времени — ускорения;
/// пустые пробы и подсказка — только у смены цвета; «Кнопки» у неё —
/// выбор по цвету сигнала (D-84). Остальные не правятся.
bool option_applies(const MeasureOptions& options, OptionRow row);
/// Строки конструктора на экране по порядку — те, что относятся к замеру.
std::vector<OptionRow> shown_rows(const MeasureOptions& options);
/// Место строки row на экране конструктора; не видна — пусто.
std::optional<int> shown_row(const MeasureOptions& options, OptionRow row);
/// Строка — переключатель; иначе — «−»/«+».
bool option_toggles(OptionRow row);
/// Переключить строку-переключатель.
void toggle_option(MeasureOptions& options, OptionRow row);
/// Шаг строки «−»/«+» на delta ступеней в границах: размер, жизнь цели,
/// число целей, жизни или секунды.
void step_option(MeasureOptions& options, OptionRow row, int delta);
/// Подпись строки и её значение для игрока.
std::string_view option_label(const MeasureOptions& options, OptionRow row);
std::string option_value(const MeasureOptions& options, OptionRow row);
/// Опции вне границ — по умолчанию; для прочитанных из файла. Возвращает,
/// сколько полей сброшено.
int reset_out_of_range(MeasureOptions& options);

/// Как живёт и засчитывается цель — из опций.
struct TargetRules {
    Nanoseconds lifetime = 0;
    bool grows = false;
    int colors = 1;  ///< цветов цели по кнопкам: 1 — только ЛКМ, 2 или 4 (D-55)
    bool moves = false;
    double speed = 1.0;  ///< множитель скорости движения: ускорение (D-57)
    bool hover = false;  ///< засчитывается наводкой, щелчки не читаются
    bool bombs = false;
    int top_reserve = 0;  ///< место сверху под подсказку кнопок, px
    Field field;          ///< поле замера: цели в его границах (D-52)
};
/// Правила цели по опциям; поле — 800×600, своё ставит замер.
TargetRules target_rules(const MeasureOptions& options);

// Опции в файлах — слова, а не числа: файл читается глазами.
std::string_view stimulus_word(Stimulus s);
std::string_view action_word(Action a);
std::string_view ending_word(Ending e);
std::string_view buttons_word(Buttons b);
std::string_view arena_word(Arena a);
std::string_view range_word(Range r);
std::string_view dash_word(Dash d);
std::string_view strafe_word(Strafe s);
std::optional<Stimulus> parse_stimulus(std::string_view word);
std::optional<Action> parse_action(std::string_view word);
std::optional<Ending> parse_ending(std::string_view word);
std::optional<Buttons> parse_buttons(std::string_view word);
std::optional<Arena> parse_arena(std::string_view word);
std::optional<Range> parse_range(std::string_view word);
std::optional<Dash> parse_dash(std::string_view word);
std::optional<Strafe> parse_strafe(std::string_view word);

/// Опции строками «ПРЕФИКС.ключ=слово» — в профиле и файле сценария
/// (D-97); prefix пусто — «ключ=слово».
void write_option_lines(std::string& out, std::string_view prefix, const MeasureOptions& o,
                        std::string_view newline);
/// Значение опции key в o; не опция — пусто, значение вне смысла — false
/// (поле не меняется).
std::optional<bool> apply_option(std::string_view key, std::string_view value, MeasureOptions& o);

}  // namespace aim::core
