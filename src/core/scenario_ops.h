#pragma once

// Операции конструктора для нейросети (D-97, D-98): что модель может
// сделать со сценарием — те же правки, что у игрока в редакторе этапов, с
// проверкой движком: границы опций и условий, число этапов и вариантов.
// Модель видит сценарий и операции в JSON — имена, описания и схемы
// параметров по-английски: это не интерфейс, а разговор с моделью. Игрок
// видит план — строки выполненных правок на своём языке — и решает,
// применить ли его; версии до применённых правок — для «Отменить».

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/json.h"
#include "core/measure.h"
#include "core/scenarios.h"

namespace aim::core {

/// Сценарий, который правит нейросеть: имя, этапы и описание игрока
/// (D-102; пусто — описание из опций).
struct ScenarioDraft {
    std::string name;
    std::vector<Stage> stages{Stage{}};
    std::string description;

    friend bool operator==(const ScenarioDraft&, const ScenarioDraft&) = default;
};

/// Операция для модели: имя, что делает, схема параметров (JSON Schema).
struct OperationSpec {
    std::string_view name;
    std::string_view description;
    Json parameters;
};
/// Пояснение пометки уверенности (mark_confidence, D-99) — не длиннее,
/// знаков.
inline constexpr int kMaxConfidenceNote = 160;

/// Все операции по порядку.
std::vector<OperationSpec> scenario_operations();
/// Правила для модели: что она делает, нумерация, пределы, стимулы, опции
/// с их значениями и границами, условие перехода.
std::string scenario_instructions();
/// Добавка к правилам, когда к запросу приложены кадры записи игры
/// (D-99): что искать в кадрах, какие опции из них следуют, честность
/// оценок и «чего не хватает».
std::string video_instructions();

/// Опции варианта для модели — только те, что относятся к замеру
/// (option_applies), словами файла сценария.
Json options_json(const MeasureOptions& options);
/// Сценарий для модели: имя, описание, этапы с вариантами и условием.
Json scenario_json(const ScenarioDraft& draft);

/// Итог операции.
struct OperationResult {
    bool ok = false;   ///< выполнена; нет — сценарий не изменился
    Json reply;        ///< модели: итог или {"error": …}
    std::string plan;  ///< игроку: строка плана; операция без правки или ошибка — пусто
};

/// Операция name с параметрами args над draft: сперва проверка, затем
/// правка целиком — или никакой.
OperationResult apply_operation(ScenarioDraft& draft, std::string_view name, const Json& args);

/// Правка сценария нейросетью: черновик от исходного и план — строки
/// выполненных правок по порядку.
class ScenarioEdit {
public:
    explicit ScenarioEdit(ScenarioDraft base) : base_(base), draft_(std::move(base)) {}

    /// Операция над черновиком; правка — строкой в план.
    OperationResult apply(std::string_view name, const Json& args);

    [[nodiscard]] const ScenarioDraft& base() const { return base_; }
    [[nodiscard]] const ScenarioDraft& draft() const { return draft_; }
    [[nodiscard]] const std::vector<std::string>& plan() const { return plan_; }
    /// Черновик отличается от исходного.
    [[nodiscard]] bool changed() const { return draft_ != base_; }

private:
    ScenarioDraft base_;
    ScenarioDraft draft_;
    std::vector<std::string> plan_;
};

/// Версии сценария до применённых правок нейросети (D-98), не больше
/// kMaxVersions: «Отменить» возвращает последнюю.
inline constexpr int kMaxVersions = 20;
class ScenarioVersions {
public:
    /// Версия до правки; лишняя — самая старая — забывается.
    void push(ScenarioDraft before);
    /// Последняя версия — и её больше нет в списке; нет версий — пусто.
    std::optional<ScenarioDraft> undo();
    [[nodiscard]] std::size_t count() const { return versions_.size(); }

private:
    std::vector<ScenarioDraft> versions_;
};

}  // namespace aim::core
