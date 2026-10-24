#pragma once

// Нейросеть в редакторе сценария (D-98): вид «Нейросеть» на месте строк
// опций — запрос игрока, «Отправить», ответ модели и план правок,
// «Применить» и «Отбросить», «Вернуть прежний»; рядом — настройки
// нейросети: поставщик, модель, адрес своего, ключ, «Запросов в день»,
// расход, проверка подключения. Без сети и окна: запросы к модели, ключ и
// запись настроек — программе (запросы ниже), итог — обратно (finished).

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/ai_agent.h"
#include "core/flow.h"
#include "core/layout.h"
#include "core/scenario_ops.h"

namespace aim::core {

/// Запрос игрока — не длиннее, знаков.
inline constexpr int kMaxAiRequestChars = 1000;

/// «Отправить»: разговор о сценарии draft по запросу request (D-98).
struct AiSend {
    ProviderSettings settings;
    ScenarioDraft draft;
    std::string request;
    int requests_per_day = kDefaultAiRequestsPerDay;
};
/// «Прервать» — или редактор закрыт посреди разговора.
struct AiCancel {};
/// «Проверить подключение»: одно обращение к модели.
struct AiCheck {
    ProviderSettings settings;
    ScenarioDraft draft;
    int requests_per_day = kDefaultAiRequestsPerDay;
};
/// Ключ поставщика — в хранилище; пустой — забыть.
struct AiSaveKey {
    Provider provider = Provider::Anthropic;
    std::string key;
};
/// Настройки нейросети изменились — записать (aim_trainer.ini).
struct SaveAi {
    AiSettings settings;
};

/// Итог разговора — от программы.
struct AiOutcome {
    bool ok = false;  ///< модель ответила; нет — error
    std::string reply;
    std::vector<std::string> plan;
    std::vector<std::string> notes;
    std::string error;
    ScenarioDraft result;  ///< сценарий после правок
    bool changed = false;  ///< result отличается от отправленного
};

/// Ключ поставщика: задан ли и его последние знаки; хранилище — системное
/// или нет и почему.
struct AiKeyState {
    bool has_key = false;
    std::string tail;
    bool persistent = false;
    std::string why;
};

/// Поле вида, куда идёт набранный текст.
enum class AiField : std::uint8_t { None, Request, Model, Url, Key };
/// Разговор: нет, ждём модель, ответ готов, прерван ошибкой.
enum class AiState : std::uint8_t { Idle, Waiting, Done, Failed };

class AiPanel {
public:
    using Request = std::variant<AiSend, AiCancel, AiCheck, AiSaveKey, SaveAi>;

    // ---- От программы ----
    void set_settings(AiSettings settings) { settings_ = std::move(settings); }
    void set_key_state(AiKeyState state) { key_ = std::move(state); }
    /// Расход за день и всего — от программы, по каждому обращению.
    void set_usage(const AiUsage& usage) { settings_.usage = usage; }
    /// Сколько обращений к модели сделано в разговоре.
    void progress(int calls) { calls_ = calls; }
    void finished(AiOutcome outcome);
    /// Итог проверки подключения: ok и текст игроку.
    void checked(bool ok, std::string text);

    // ---- Редактор ----
    /// Редактор открыт заново: прежний разговор, план и версии — забыты;
    /// запрос — набран, как был.
    void reset();
    /// Вид «Нейросеть» открыт: текст — в поле запроса.
    void focus_request() { field_ = settings_open_ ? AiField::None : AiField::Request; }
    /// Набор — в имя сценария: поле вида отпущено (ключ — в хранилище).
    void release_focus();
    /// Щелчок в виде; current — сценарий редактора. «Применить» и «Вернуть
    /// прежний» — новый сценарий редактора; иначе — пусто.
    std::optional<ScenarioDraft> click(Vec2 p, const ScenarioDraft& current);
    /// Enter — «Отправить» в поле запроса, в поле настроек — записать его;
    /// Backspace — знак назад. true — клавиша взята видом.
    bool key(Key key, const ScenarioDraft& current);
    void text(std::string_view text);
    /// Редактор закрыт: ждём модель — прервать.
    void close();

    std::vector<Request> take_requests() { return std::exchange(requests_, {}); }

    // ---- Что видно ----
    [[nodiscard]] const AiSettings& settings() const { return settings_; }
    [[nodiscard]] const AiKeyState& key_state() const { return key_; }
    [[nodiscard]] bool settings_open() const { return settings_open_; }
    [[nodiscard]] AiField field() const { return field_; }
    [[nodiscard]] const std::string& request() const { return request_; }
    /// Набираемый ключ: на экране — точками.
    [[nodiscard]] const std::string& key_input() const { return key_input_; }
    [[nodiscard]] AiState state() const { return state_; }
    [[nodiscard]] int calls() const { return calls_; }
    [[nodiscard]] const AiOutcome& outcome() const { return outcome_; }
    /// Ошибка до отправки или итог «Прервать»; нет — пусто.
    [[nodiscard]] const std::string& notice() const { return notice_; }
    [[nodiscard]] std::size_t versions() const { return versions_.count(); }
    /// План можно применить: модель ответила и сценарий изменился.
    [[nodiscard]] bool can_apply() const { return state_ == AiState::Done && outcome_.changed; }
    [[nodiscard]] bool checking() const { return checking_; }
    [[nodiscard]] const std::string& check_text() const { return check_text_; }
    [[nodiscard]] bool check_ok() const { return check_ok_; }

private:
    void send(const ScenarioDraft& current);
    /// Почему отправить нельзя; можно — пусто.
    [[nodiscard]] std::string blocker() const;
    void click_settings(Vec2 p, const ScenarioDraft& current);
    /// Поле f — в фокус: прежнее поле настроек записывается.
    void focus(AiField f);
    void save_settings() { requests_.emplace_back(SaveAi{.settings = settings_}); }
    std::string& model();

    AiSettings settings_;
    AiKeyState key_;
    bool settings_open_ = false;
    AiField field_ = AiField::None;
    std::string request_;
    std::string key_input_;
    AiState state_ = AiState::Idle;
    int calls_ = 0;
    AiOutcome outcome_;
    std::string notice_;
    ScenarioVersions versions_;
    bool checking_ = false;
    std::string check_text_;
    bool check_ok_ = false;
    std::vector<Request> requests_;
};

}  // namespace aim::core
