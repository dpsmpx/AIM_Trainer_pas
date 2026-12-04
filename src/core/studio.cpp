#include "core/studio.h"

#include <algorithm>
#include <utility>

#include "core/lang.h"
#include "core/scenario_file.h"

namespace aim::core {

StudioState studio_state(const Scenario& s) {
    return {.name = s.name, .stages = s.stages, .about = s.about};
}

// ---- Вкладки ----

Studio::Tab* Studio::tab() {
    return current_ >= 0 && current_ < tab_count() ? &tabs_[static_cast<std::size_t>(current_)]
                                                   : nullptr;
}

const Studio::Tab* Studio::tab() const {
    return current_ >= 0 && current_ < tab_count() ? &tabs_[static_cast<std::size_t>(current_)]
                                                   : nullptr;
}

int Studio::tab_scenario(int tab) const {
    return tab >= 0 && tab < tab_count() ? tabs_[static_cast<std::size_t>(tab)].id : 0;
}

const Scenario* Studio::scenario_of(int tab) const {
    const int id = tab_scenario(tab);
    return id > 0 ? find_scenario(profile_, id) : nullptr;
}

std::optional<int> Studio::tab_of(int id) const {
    const auto it = std::ranges::find(tabs_, id, &Tab::id);
    if (it == tabs_.end()) return std::nullopt;
    return static_cast<int>(it - tabs_.begin());
}

const Scenario* Studio::scenario() const {
    const Tab* t = tab();
    return t != nullptr ? find_scenario(profile_, t->id) : nullptr;
}

void Studio::add_tab(const Scenario& s) {
    Tab t;
    t.id = s.id;
    t.states.push_back(studio_state(s));
    t.open_version = s.about.version;
    t.open_key = scenario_key(s.stages);
    t.sets = played_sets(s);
    // Код при открытии — без истории: отменять в нём нечего.
    t.code.reset(write_scenario_code(s.name, s.stages, s.about));
    t.code_seen = t.code.text();
    tabs_.push_back(std::move(t));
    current_ = tab_count() - 1;
}

void Studio::erase_tab(int index) {
    tabs_.erase(tabs_.begin() + index);
    if (tabs_.empty())
        current_ = -1;
    else if (current_ > index)
        --current_;
    else if (current_ == index)
        current_ = std::min(index, tab_count() - 1);
}

bool Studio::open(int id) {
    // Свой — номер с 1; предустановленный — только копией (D-109).
    if (id <= 0) return false;
    if (const std::optional<int> t = tab_of(id)) {
        current_ = *t;
        return true;
    }
    const Scenario* s = find_scenario(profile_, id);
    if (s == nullptr) return false;
    add_tab(*s);
    return true;
}

std::optional<int> Studio::create(StudioState state) {
    std::vector<Scenario>& list = profile_.scenarios;
    if (std::cmp_greater_equal(list.size(), kMaxScenarios)) return std::nullopt;
    std::string name = clean_name(state.name);
    if (name.empty()) name = std::string(tr("Новый сценарий"));
    if (state.stages.empty()) state.stages = {Stage{}};
    reset_out_of_range(state.about);
    state.about.version = 1;
    const int id = allocate_scenario_id(profile_);
    if (id == 0) return std::nullopt;
    list.push_back({.name = free_name(profile_, name),
                    .stages = std::move(state.stages),
                    .builtin = {},
                    .id = id,
                    .adapt = {},
                    .about = std::move(state.about)});
    // Новый свой — закреплён (D-109).
    core::pin(profile_, id);
    requests_.emplace_back(SaveProfile{});
    add_tab(list.back());
    return id;
}

std::optional<int> Studio::copy(int entry) {
    const int id = copy_preset(profile_, entry);
    if (id == 0) return std::nullopt;
    core::pin(profile_, id);
    requests_.emplace_back(SaveProfile{});
    open(id);
    return id;
}

void Studio::close(int tab) {
    if (tab < 0 || tab >= tab_count()) return;
    settle(tabs_[static_cast<std::size_t>(tab)]);
    erase_tab(tab);
}

void Studio::select(int tab) {
    if (tab >= 0 && tab < tab_count()) current_ = tab;
}

void Studio::remove(int id) {
    if (id <= 0 || find_scenario(profile_, id) == nullptr) return;
    // Каталог реплеев — вместе со сценарием (D-87): его наборы не
    // переносятся.
    if (const std::optional<int> t = tab_of(id)) erase_tab(*t);
    requests_.emplace_back(ScenarioDeleted{.scenario = id});
    delete_own(profile_, id);
    requests_.emplace_back(SaveProfile{});
}

void Studio::pin(int id, bool on) {
    if (find_scenario(profile_, id) == nullptr || is_pinned(profile_, id) == on) return;
    if (on)
        core::pin(profile_, id);
    else
        unpin(profile_, id);
    requests_.emplace_back(SaveProfile{});
}

void Studio::reset() {
    tabs_.clear();
    current_ = -1;
}

// ---- Правка ----

StudioState Studio::state() const {
    const Scenario* s = scenario();
    return s != nullptr ? studio_state(*s) : StudioState{};
}

StudioState Studio::put(const Tab& t, StudioState state, bool exact) {
    Scenario& s = *find_scenario(profile_, t.id);
    const std::string name = clean_name(state.name);
    // Отмена и повтор, а с ними и любое имя, что сценарий вкладки уже носил
    // («Вернуть прежний» нейросети, код), — как было: оно уже без повтора, а
    // то и совпадает с именем предустановленного у сценария прежних
    // профилей.
    const bool held = std::ranges::any_of(
        t.states, [&](const StudioState& earlier) { return earlier.name == name; });
    if ((exact || held) && !name.empty())
        s.name = name;
    else if (!name.empty() && name != s.name)
        s.name = free_name(profile_, name, s.id);
    if (!state.stages.empty()) s.stages = std::move(state.stages);
    reset_out_of_range(state.about);
    // Этапы по сути другие, чем при открытии вкладки, — версия на 1 больше
    // (D-102); вернулись к прежним — прежняя.
    state.about.version = t.open_version + (scenario_key(s.stages) != t.open_key ? 1 : 0);
    s.about = std::move(state.about);
    return studio_state(s);
}

bool Studio::record(Tab& t, StudioState state, std::string_view merge) {
    const Scenario* s = find_scenario(profile_, t.id);
    if (s == nullptr) return false;
    const StudioState before = studio_state(*s);
    StudioState after = put(t, std::move(state));
    if (after == before) return false;
    t.states.resize(t.at + 1);  // повтор отменённого — уже нет
    if (!merge.empty() && merge == t.merge && t.at > 0) {
        t.states[t.at] = std::move(after);
    } else {
        t.states.push_back(std::move(after));
        ++t.at;
        if (std::cmp_greater(t.states.size(), kMaxUndo + 1)) {
            t.states.erase(t.states.begin());
            --t.at;
        }
    }
    t.merge = merge;
    requests_.emplace_back(SaveProfile{});
    return true;
}

bool Studio::apply(StudioState state, std::string_view merge) {
    Tab* t = tab();
    if (t == nullptr || !record(*t, std::move(state), merge)) return false;
    rewrite_code(*t);
    return true;
}

void Studio::break_merge() {
    if (Tab* t = tab()) t->merge.clear();
}

bool Studio::can_undo() const {
    const Tab* t = tab();
    return t != nullptr && t->at > 0;
}

bool Studio::can_redo() const {
    const Tab* t = tab();
    return t != nullptr && t->at + 1 < t->states.size();
}

void Studio::restore(Tab& t) {
    if (find_scenario(profile_, t.id) == nullptr) return;
    t.states[t.at] = put(t, t.states[t.at], true);
    t.merge.clear();
    requests_.emplace_back(SaveProfile{});
    rewrite_code(t);
}

bool Studio::undo() {
    Tab* t = tab();
    if (t == nullptr || t->at == 0) return false;
    --t->at;
    restore(*t);
    return true;
}

bool Studio::redo() {
    Tab* t = tab();
    if (t == nullptr || t->at + 1 >= t->states.size()) return false;
    ++t->at;
    restore(*t);
    return true;
}

// ---- Код ----

TextEdit& Studio::code() {
    Tab* t = tab();
    return t != nullptr ? t->code : no_code_;
}

const TextEdit& Studio::code() const {
    const Tab* t = tab();
    return t != nullptr ? t->code : no_code_;
}

const std::optional<CodeError>& Studio::code_error() const {
    const Tab* t = tab();
    return t != nullptr ? t->error : no_error_;
}

void Studio::rewrite_code(Tab& t) const {
    const Scenario* s = find_scenario(profile_, t.id);
    if (s == nullptr) return;
    std::string text = write_scenario_code(s->name, s->stages, s->about);
    t.error.reset();
    if (t.code.text() != text) {
        // Курсор — на той же строке и столбце нового текста; одной
        // правкой: отмена окна «Код» её вернёт.
        const LineColumn at = t.code.position(t.code.caret());
        t.code.replace_all(text, TextEdit(text).offset(at));
    }
    t.code_seen = std::move(text);
}

bool Studio::code_changed() {
    Tab* t = tab();
    if (t == nullptr || t->code.text() == t->code_seen) return false;
    t->code_seen = t->code.text();
    ScenarioCode c = read_scenario_code(t->code_seen, CodeMode::Strict);
    if (!c.ok) {
        // Строгий разбор не годится — всегда с ошибкой.
        t->error = std::move(c.error);
        return false;
    }
    t->error.reset();
    // Имени в коде нет — прежнее; версию даёт вкладка (D-102), а не код.
    return record(
        *t, {.name = std::move(c.name), .stages = std::move(c.stages), .about = std::move(c.about)},
        kCodeMerge);
}

// ---- Записи ----

void Studio::settle(Tab& t) {
    const Scenario* s = find_scenario(profile_, t.id);
    if (s == nullptr) return;
    std::vector<MeasureOptions> gone;
    for (const MeasureOptions& o : t.sets)
        if (!plays_set(*s, o)) gone.push_back(o);
    if (!gone.empty())
        requests_.emplace_back(ScenarioChanged{.scenario = t.id, .gone = std::move(gone)});
    t.sets = played_sets(*s);
}

void Studio::settle() {
    for (Tab& t : tabs_)
        settle(t);
}

std::vector<StudioRequest> Studio::take_requests() {
    return std::exchange(requests_, {});
}

}  // namespace aim::core
