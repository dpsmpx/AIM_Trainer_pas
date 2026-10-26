#pragma once

// Адаптивные упражнения (D-100): правило этапа «Усложнять» — опция, её
// значение на лёгкой и на трудной ступени и число ступеней. Значение на
// ступени — поровну между краями, к шагу опции в конструкторе; у слов
// (дальность, перебежка) — по их порядку. Ступень игрока меняется между
// замерами «лесенкой» Левитта 2-вниз-1-вверх: два успеха подряд — ступень
// трудней, неудача — легче. Без окна и файлов.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "core/measure.h"

namespace aim::core {

/// Ступеней — не меньше и не больше; по умолчанию.
inline constexpr int kMinAdaptSteps = 2;
inline constexpr int kMaxAdaptSteps = 10;
inline constexpr int kDefaultAdaptSteps = 5;
/// Успехов подряд до ступени трудней.
inline constexpr int kAdaptSuccessesUp = 2;
/// Условие, которое редактор ставит этапу без условия, включая
/// «Усложнять»; им же судится успех этапа, если условия нет в файле.
inline constexpr int kAdaptAccuracy = 80;
inline constexpr int kAdaptReactionMs = 400;
/// У стрейфа — удержание прицела, % (D-106).
inline constexpr int kAdaptHold = 70;

/// Опции, которые можно усложнять: значения у них идут по порядку.
enum class AdaptOption : std::uint8_t { Size, Lifetime, Targets, Lives, Range, Dash };
inline constexpr int kAdaptOptions = 6;

/// Опцию можно усложнять у варианта m: её строка относится к замеру, а
/// жизни — только у окончания по жизням.
bool adapt_applies(AdaptOption o, const MeasureOptions& m);
/// Ключ опции — тот же, что в файле сценария («size», «lifetime_ms»…).
std::string_view adapt_key(AdaptOption o);
std::optional<AdaptOption> parse_adapt_key(std::string_view key);
/// Строка конструктора опции: подпись и значение для игрока.
OptionRow adapt_row(AdaptOption o);

/// Значения опции: число — границы и шаг конструктора; слово — номера
/// слов по порядку (у дальности — без «любая»), шаг 1.
struct AdaptLimits {
    int min = 0;
    int max = 0;
    int step = 1;
};
AdaptLimits adapt_limits(AdaptOption o);

/// Правило этапа «Усложнять»: опция и её значения на лёгкой и трудной
/// ступени (число опции или номер слова), число ступеней.
struct Adaptation {
    std::optional<AdaptOption> option;  ///< нет — правила нет
    int easy = 0;
    int hard = 0;
    int steps = kDefaultAdaptSteps;

    [[nodiscard]] bool active() const { return option.has_value(); }
    friend bool operator==(const Adaptation&, const Adaptation&) = default;
};
/// Правило на опцию o: края — значение опции в options (лёгкое) и самое
/// трудное по направлению, где опция становится трудней.
Adaptation default_adaptation(AdaptOption o, const MeasureOptions& options);
/// Край правила на delta шагов опции: в её границах и не равен другому
/// краю (тогда — шагом дальше, если есть куда). hard — трудный край.
void step_adapt_end(Adaptation& a, bool hard, int delta);
/// Ступеней на delta: 2…10, но не больше значений между краями.
void step_adapt_steps(Adaptation& a, int delta);
/// Значение опции на ступени step (1…steps; вне — к краю).
int adapt_value(const Adaptation& a, int step);
/// Опции варианта на ступени: значение — в опцию правила.
MeasureOptions at_step(MeasureOptions options, const Adaptation& a, int step);
/// Правило в границах: ступени 2…10, края — в пределах опции и к шагу,
/// края равны — правило снято. Возвращает, сколько сброшено.
int reset_out_of_range(Adaptation& a);
/// Значение словом — для файла: число — цифрами, иначе — слово опции.
std::string adapt_word(AdaptOption o, int value);
std::optional<int> parse_adapt_value(AdaptOption o, std::string_view word);
/// Ключ правила: изменилось — ступень игрока снова с первой (D-100).
std::string adapt_rule_key(const Adaptation& a);

/// Ступень игрока на этапе: сейчас, успехов подряд на ней, лучшая (0 —
/// успехов ещё не было), ключ правила, по которому она ведётся.
struct AdaptState {
    int step = 1;
    int streak = 0;
    int best = 0;
    std::string rule;

    friend bool operator==(const AdaptState&, const AdaptState&) = default;
};
/// Ступень к правилу a: ключ другой — заново с первой; ступень — в
/// границах.
void adapt_sync(AdaptState& s, const Adaptation& a);
/// Итог замера на ступени: успех — в серию, два подряд — ступень трудней;
/// неудача — ступень легче, серия — с нуля.
void adapt_after(AdaptState& s, const Adaptation& a, bool success);

}  // namespace aim::core
