#pragma once

// «Конструктор» без окна (D-110): вкладки — открытые свои сценарии, как
// файлы в IDE; правка сценария вкладки из любого окна применяется сразу —
// в профиле, и программа пишет файлы (SaveProfile): автосохранение. Отмена
// и повтор — по вкладке, через окна: правки подряд с одним ключом слияния
// (набор в поле, ползунок) — одной правкой. Код вкладки (D-111) — текст
// окна «Код»: строго прочитан — применён, с ошибкой — не применяется, пока
// её не исправят; правка в других окнах, отмена и повтор — код переписан
// автоформатом. У окна «Код» своя отмена правок текста (TextEdit): её итог
// применяется, как набор. Версия сценария (D-102) растёт раз за открытие
// вкладки — когда этапы по сути другие, чем при открытии; наборы, которых
// сценарий больше не играет (реплей рекорда — другому, D-95), — при
// закрытии вкладки и «Начать» (settle). Предустановленные не правятся
// (D-109): во вкладку — только копией. Окна и их вид — программа;
// раскладка окон — core/dock.h.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "core/measure.h"
#include "core/profile.h"
#include "core/scenario_code.h"
#include "core/scenarios.h"
#include "core/text_edit.h"

namespace aim::core {

/// Записать профиль: изменились настройки, тема, туториал, сценарии.
struct SaveProfile {};
/// Сценарий id больше не играет наборы gone («Сохранить», D-95, D-97):
/// их реплеи рекорда — другому сценарию или в replays/.
struct ScenarioChanged {
    int scenario = 0;
    std::vector<MeasureOptions> gone;
};
/// Сценарий id удалён — с каталогом реплеев (D-87).
struct ScenarioDeleted {
    int scenario = 0;
};
using StudioRequest = std::variant<SaveProfile, ScenarioChanged, ScenarioDeleted>;

/// Что правится во вкладке и отменяется: имя (как в профиле), этапы и всё
/// о сценарии.
struct StudioState {
    std::string name;
    std::vector<Stage> stages{Stage{}};
    ScenarioAbout about;

    friend bool operator==(const StudioState&, const StudioState&) = default;
};
/// Сценарий s — в правку.
StudioState studio_state(const Scenario& s);

/// Ключ слияния кода: применённые подряд правки текста — одна правка.
inline constexpr std::string_view kCodeMerge = "code";

class Studio {
public:
    explicit Studio(Profile& profile) : profile_(profile) {}

    // ---- Вкладки ----

    /// Свой сценарий id — во вкладку и выбран: уже открыт — его вкладка,
    /// иначе новая в конец. Нет такого своего — false.
    bool open(int id);
    /// Новый свой сценарий state (мастер D-101, «Загрузить» D-111): в конец
    /// своих, закреплён (D-109), версия 1, имя без повтора — во вкладке.
    /// Список своих полон — пусто, иначе его номер.
    std::optional<int> create(StudioState state);
    /// Копия предустановленного записи entry (D-109) — свой, закреплён, во
    /// вкладке. Список полон или записи нет — пусто.
    std::optional<int> copy(int entry);
    /// Закрыть вкладку tab: сценарий остаётся (D-110); выбранной становится
    /// правая соседняя, нет — левая.
    void close(int tab);
    void select(int tab);
    /// Удалить свой сценарий id (окно «Сценарии»): с каталогом реплеев
    /// (D-87), открепляется (D-109); его вкладка закрывается.
    void remove(int id);
    /// Другой профиль: вкладок нет.
    void reset();
    /// Закрепить сценарий id на главном экране или открепить (D-109): свой
    /// и предустановленный; записать профиль.
    void pin(int id, bool on);
    /// Профиль — для списков окон «Сценарии» и «Предустановленные».
    [[nodiscard]] const Profile& profile() const { return profile_; }

    [[nodiscard]] int tab_count() const { return static_cast<int>(tabs_.size()); }
    /// Выбранная вкладка; вкладок нет — −1.
    [[nodiscard]] int current() const { return current_; }
    /// Номер сценария вкладки tab; нет такой — 0.
    [[nodiscard]] int tab_scenario(int tab) const;
    /// Сценарий вкладки tab — в профиле; нет — nullptr.
    [[nodiscard]] const Scenario* scenario_of(int tab) const;
    /// Вкладка сценария id; не открыт — пусто.
    [[nodiscard]] std::optional<int> tab_of(int id) const;
    /// Сценарий выбранной вкладки — в профиле; вкладок нет — nullptr.
    [[nodiscard]] const Scenario* scenario() const;

    // ---- Правка ----

    /// Сценарий выбранной вкладки — как правится; вкладок нет — пустой.
    [[nodiscard]] StudioState state() const;
    /// Сценарий вкладки — state (правка в окне «Опции», «Этапы», «О
    /// сценарии»): применён, записан, в историю вкладки; код переписан.
    /// Имя пустое — прежнее; повтор чужого — с номером (free_name). merge —
    /// ключ слияния: та же правка подряд с тем же непустым ключом — одной
    /// правкой. Ничего не изменилось — false.
    bool apply(StudioState state, std::string_view merge = {});
    /// Следующая правка — отдельной, даже с тем же ключом (окно сменилось,
    /// поле покинуто).
    void break_merge();
    [[nodiscard]] bool can_undo() const;
    [[nodiscard]] bool can_redo() const;
    /// Ctrl+Z / Ctrl+Y вне окна «Код»: правка вкладки назад и вперёд —
    /// применена, записана, код переписан.
    bool undo();
    bool redo();

    // ---- Код (D-111) ----

    /// Текст окна «Код» выбранной вкладки; вкладок нет — пустой.
    [[nodiscard]] TextEdit& code();
    [[nodiscard]] const TextEdit& code() const;
    /// Текст кода правили (окно «Код»: набор, вставка, заготовка, его
    /// отмена): строго прочитан — применён одной правкой с прежними
    /// подряд (kCodeMerge), текст не переписывается; ошибка — code_error,
    /// сценарий прежний. Текст тот же — ничего. Применён — true.
    bool code_changed();
    /// Ошибка кода выбранной вкладки; нет — пусто.
    [[nodiscard]] const std::optional<CodeError>& code_error() const;

    // ---- Записи ----

    /// «Начать», выход из «Конструктора»: наборы, которые сценарии вкладок
    /// играли при открытии (или прошлом settle) и больше не играют, —
    /// ScenarioChanged (D-95).
    void settle();
    std::vector<StudioRequest> take_requests();

private:
    struct Tab {
        int id = 0;
        // История: states[0] — при открытии; at — нынешнее.
        std::vector<StudioState> states;
        std::size_t at = 0;
        std::string merge;  // ключ последней правки; пусто — не сливать
        // Версия и ключ этапов при открытии (D-102).
        int open_version = 1;
        std::string open_key;
        // Наборы при открытии или прошлом settle (D-95).
        std::vector<MeasureOptions> sets;
        TextEdit code;
        std::string code_seen;  // текст кода, который уже разобран
        std::optional<CodeError> error;
    };

    Tab* tab();
    [[nodiscard]] const Tab* tab() const;
    /// Вкладка сценария s — в конец, выбрана.
    void add_tab(const Scenario& s);
    /// Убрать вкладку index; выбранная — правая соседняя, нет — левая.
    void erase_tab(int index);
    /// state — в сценарий вкладки t: имя без повтора (exact — отмена и
    /// повтор, и имя, что сценарий вкладки уже носил, — как было), версия от
    /// этапов; возвращает, каким он стал.
    StudioState put(const Tab& t, StudioState state, bool exact = false);
    /// Правка вкладки t — state: в сценарий и в историю (merge — ключ
    /// слияния), записать. Ничего не изменилось — false.
    bool record(Tab& t, StudioState state, std::string_view merge);
    /// Нынешнее состояние истории — в сценарий (отмена, повтор).
    void restore(Tab& t);
    /// Код вкладки t — заново из сценария; курсор — на той же строке и
    /// столбце.
    void rewrite_code(Tab& t) const;
    /// Наборы вкладки t, которых сценарий больше не играет, — в запросы.
    void settle(Tab& t);

    Profile& profile_;
    std::vector<Tab> tabs_;
    int current_ = -1;
    TextEdit no_code_;  // код без вкладок
    std::optional<CodeError> no_error_;
    std::vector<StudioRequest> requests_;
};

}  // namespace aim::core
