#include "core/menu.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "core/catalog.h"
#include "core/help.h"
#include "core/lang.h"
#include "core/profile_file.h"
#include "core/records.h"
#include "core/scenario_file.h"

namespace aim::core {

Menu::Menu(Profile& profile, int profile_number, bool show_tutorial)
    : profile_(profile),
      profile_number_(profile_number),
      tutorial_(show_tutorial),
      studio_(profile) {
    set_profile_number(profile_number);
}

std::string_view row_command_label(RowCommand c) {
    switch (c) {
        case RowCommand::Unpin: return tr("Открепить");
        case RowCommand::Up: return tr("Выше");
        case RowCommand::Down: return tr("Ниже");
        case RowCommand::Studio: return tr("Открыть в Конструкторе");
    }
    return {};
}

void Menu::enter(Nanoseconds now) {
    entered_at_ = now;
    quit_asked_ = false;
    row_menu_.reset();
}

ListFilter Menu::list_filter() const {
    return live_filter(pinned_scenarios(profile_), filter_);
}

const Scenario* Menu::row_scenario(int index) const {
    if (index < 0 || index >= pins()) return nullptr;
    return find_scenario(profile_, profile_.pinned.at(static_cast<std::size_t>(index)));
}

std::vector<int> Menu::list_items() const {
    const ListFilter filter = list_filter();
    std::vector<int> items;
    for (int i = 0; i < pins(); ++i)
        if (const Scenario* s = row_scenario(i); s != nullptr && fits_filter(*s, filter))
            items.push_back(i);
    items.push_back(pins());
    items.push_back(pins() + 1);
    return items;
}

int Menu::list_rows() const {
    // Подходящие фильтру закреплённые, «Новый сценарий» и «+ Из каталога».
    return static_cast<int>(list_items().size());
}

int Menu::selected() const {
    // Выбранный может быть и скрыт фильтром: плашка — его.
    return std::clamp(selected_, 0, pins());
}

MeasureOptions Menu::selected_options() const {
    const int i = selected();
    if (i >= pins()) return {};
    return pinned_options(profile_, i);
}

void Menu::select_pinned(int id) {
    const auto it = std::ranges::find(profile_.pinned, id);
    if (it == profile_.pinned.end()) return;
    selected_ = static_cast<int>(it - profile_.pinned.begin());
    profile_.selected = selected_;
    show_row(selected_);
}

bool Menu::wants_text() const {
    if (code_focused()) return true;
    if (panel_ == Panel::Studio && !tutorial_ && studio_.focus() == DockWindow::Ai &&
        ai_.field() != AiField::None)
        return true;
    return panel_ == Panel::Calibration && !tutorial_;
}

void Menu::set_shots(std::vector<std::optional<double>> visible) {
    shot_frames_.assign(visible.size(), 0);
    shot_visible_ = std::move(visible);
}

std::optional<double> Menu::shot_correction() const {
    return camera_correction(shot_visible_, shot_frames_);
}

void Menu::set_sensor_result(std::optional<double> correction, int seen, int flips) {
    sensor_correction_ = correction;
    sensor_seen_ = seen;
    sensor_flips_ = flips;
}

bool Menu::can_save_hardware() const {
    if (clean_hardware_name(calibration_.name).empty()) return false;
    switch (calibration_.method) {
        case HardwareMethod::Camera: return shot_correction().has_value();
        case HardwareMethod::Sensor: return sensor_correction_.has_value();
        case HardwareMethod::Numbers: break;
    }
    return true;
}

void Menu::save_hardware() {
    if (!can_save_hardware()) return;
    HardwareSet set = calibration_;
    set.name = clean_hardware_name(set.name);
    // Съёмка мерит цепочку целиком: поправка — общая, в monitor_ms (D-89).
    if (set.method == HardwareMethod::Camera) {
        set.monitor_ms = clamp_correction(shot_correction().value_or(0.0), kMaxMonitorMs);
        set.mouse_ms = 0.0;
    }
    // Вторая мышь мерит монитор; мышь — из обзоров, как при вводе чисел.
    if (set.method == HardwareMethod::Sensor)
        set.monitor_ms = clamp_correction(sensor_correction_.value_or(0.0), kMaxMonitorMs);
    requests_.emplace_back(SaveHardware{.set = std::move(set)});
    panel_ = Panel::Settings;
}

void Menu::click_calibration(Vec2 p) {
    // Вкладки способа: ввод чисел, съёмка и вторая мышь (D-89).
    for (const HardwareMethod m :
         {HardwareMethod::Numbers, HardwareMethod::Camera, HardwareMethod::Sensor}) {
        if (calibration_tab(static_cast<int>(m)).contains(p)) {
            calibration_.method = m;
            return;
        }
    }
    if (calibration_button(CalibrationButton::Save).contains(p)) {
        save_hardware();
        return;
    }
    if (calibration_button(CalibrationButton::Cancel).contains(p)) {
        panel_ = Panel::Settings;
        return;
    }
    if (calibration_.method == HardwareMethod::Camera) {
        if (calibration_shoot_button().contains(p)) {
            requests_.emplace_back(StartShoot{});
            return;
        }
        // Кадров на видео у вспышки i — «−»/«+».
        for (int i = 0; i < static_cast<int>(shot_frames_.size()) && i < kMaxShots; ++i) {
            int& f = shot_frames_.at(static_cast<std::size_t>(i));
            if (calibration_shot_minus(i).contains(p)) f = std::max(f - 1, 0);
            if (calibration_shot_plus(i).contains(p)) f = std::min(f + 1, kMaxShotFrames);
        }
        return;
    }
    // Поправки — шагом kHardwareStepMs в своих границах (D-89).
    const auto step = [](double& value, double max_ms, int delta) {
        value = clamp_correction(value + delta * kHardwareStepMs, max_ms);
    };
    if (calibration_.method == HardwareMethod::Sensor) {
        // Замер — только со своим потоком сырого ввода (Windows, D-24).
        if (calibration_shoot_button().contains(p) && sensor_available_)
            requests_.emplace_back(StartSensor{});
        else if (sensor_mouse_minus().contains(p))
            step(calibration_.mouse_ms, kMaxMouseMs, -1);
        else if (sensor_mouse_plus().contains(p))
            step(calibration_.mouse_ms, kMaxMouseMs, 1);
        return;
    }
    if (calibration_minus(kCalibrationMonitor).contains(p)) {
        step(calibration_.monitor_ms, kMaxMonitorMs, -1);
    } else if (calibration_plus(kCalibrationMonitor).contains(p)) {
        step(calibration_.monitor_ms, kMaxMonitorMs, 1);
    } else if (calibration_minus(kCalibrationMouse).contains(p)) {
        step(calibration_.mouse_ms, kMaxMouseMs, -1);
    } else if (calibration_plus(kCalibrationMouse).contains(p)) {
        step(calibration_.mouse_ms, kMaxMouseMs, 1);
    }
    // Мимо панели — ничего: набранное не теряется от случайного щелчка.
}

void Menu::key_calibration(Key key) {
    switch (key) {
        case Key::Escape: panel_ = Panel::Settings; return;
        case Key::Enter: save_hardware(); return;
        case Key::Backspace: calibration_.name = drop_last_char(calibration_.name); return;
        // Буквы и пробел — текстом (text), не клавишами.
        case Key::Space:
        case Key::R:
        case Key::M:
        case Key::Up:
        case Key::Down:
        case Key::PageUp:
        case Key::PageDown:
        case Key::Left:
        case Key::Right:
        case Key::Home:
        case Key::End:
        case Key::Delete:
        case Key::Tab:
        case Key::Shortcut: return;
    }
}

void Menu::scroll_menu(int rows) {
    list_scroll_ = std::clamp(list_scroll_ + rows, 0, std::max(0, list_rows() - kMenuRows));
}

void Menu::show_row(int index) {
    // Строка сценария index в списке с фильтром; скрыт фильтром — прокрутка
    // как была.
    const std::vector<int> items = list_items();
    if (const auto at = std::ranges::find(items, index); at != items.end()) {
        const auto row = static_cast<int>(at - items.begin());
        if (row < list_scroll_) list_scroll_ = row;
        if (row >= list_scroll_ + kMenuRows) list_scroll_ = row - kMenuRows + 1;
    }
    scroll_menu(0);
}

void Menu::hover(Vec2 cursor, Nanoseconds now) {
    // Наведение только подсвечивает строку: выбирает щелчок (D-70).
    hovered_.reset();
    if (tutorial_ || panel_ != Panel::None || quit_asked_) return;
    const std::vector<int> items = list_items();
    const int rows = std::min(kMenuRows, static_cast<int>(items.size()) - list_scroll_);
    for (int i = 0; i < rows; ++i) {
        if (menu_row(i, since_entered(now)).contains(cursor)) {
            const int index = list_scroll_ + i;
            hovered_ = items.at(static_cast<std::size_t>(index));
            return;
        }
    }
}

void Menu::select(int index) {
    selected_ = index;
    // «Новый сценарий» — не сценарий профиля: в профиле — только закреплённые.
    if (index < pins() && profile_.selected != index) {
        profile_.selected = index;
        requests_.emplace_back(SaveProfile{});
    }
}

Nanoseconds Menu::since_entered(Nanoseconds t) const {
    return t > entered_at_ ? t - entered_at_ : 0;
}

void Menu::theme_saved() {
    if (panel_ == Panel::ThemeEditor) panel_ = Panel::Settings;
}

void Menu::set_profile_number(int number) {
    profile_number_ = number;
    // Другой профиль — другие сессии здоровья: оценка — заново.
    health_cached_ = false;
    filter_ = {};
    row_menu_.reset();
    // Вкладки «Конструктора» — сценарии прежнего профиля.
    studio_.studio().reset();
    if (panel_ == Panel::Studio) panel_ = Panel::None;
    selected_ = std::clamp(profile_.selected, 0, pins());
    show_row(selected_);
}

void Menu::close_tutorial() {
    tutorial_ = false;
    profile_.tutorial_seen = true;
    requests_.emplace_back(SaveProfile{});
}

std::optional<RunPlan> Menu::start_selected() {
    const int i = selected();
    const Scenario* s = row_scenario(i);
    if (s == nullptr) {
        open_wizard();
        return std::nullopt;
    }
    if (profile_.selected != i) {
        profile_.selected = i;
        requests_.emplace_back(SaveProfile{});
    }
    run_scenario_ = s->id;
    return s->stages;
}

void Menu::open_wizard() {
    wizard_ = Wizard{};
    wizard_studio_ = false;
    panel_ = Panel::Wizard;
}

std::optional<int> Menu::wizard_into_studio(bool empty) {
    // Сценарий мастера — сразу свой (автосохранение, D-110): закреплён, во
    // вкладке «Конструктора».
    StudioState state;
    state.name = empty ? std::string(tr("Новый сценарий")) : std::string(wizard_.name());
    if (!empty) state.stages = wizard_.stages();
    const std::optional<int> id = studio_.studio().create(std::move(state));
    if (!id) {
        close_wizard();
        return std::nullopt;
    }
    wizard_studio_ = false;
    studio_.enter();
    panel_ = Panel::Studio;
    return id;
}

void Menu::close_wizard() {
    panel_ = wizard_studio_ ? Panel::Studio : Panel::None;
    wizard_studio_ = false;
}

std::optional<RunPlan> Menu::click_wizard(Vec2 p) {
    const auto answers = static_cast<int>(wizard_.answers().size());
    for (int i = 0; i < answers; ++i) {
        if (wizard_answer(i).contains(p)) {
            wizard_.choose(i);
            return std::nullopt;
        }
    }
    for (int s = 0; s < kWizardSteps; ++s) {
        if (wizard_step_tab(s).contains(p)) {
            wizard_.go(static_cast<WizardStep>(s));
            return std::nullopt;
        }
    }
    const std::vector<WizardRow> rows = wizard_.rows();
    for (int r = 0; r < static_cast<int>(rows.size()) && r < kWizardRows; ++r) {
        if (!wizard_row(r).contains(p)) continue;
        const WizardRow& row = rows.at(static_cast<std::size_t>(r));
        if (Wizard::toggles(row)) {
            wizard_.toggle(row);
        } else if (wizard_minus(r).contains(p)) {
            wizard_.step_row(row, -1);
        } else if (wizard_plus(r).contains(p)) {
            wizard_.step_row(row, 1);
        }
        return std::nullopt;
    }
    if (wizard_button(WizardButton::Back).contains(p)) {
        // На первом шаге — «Пустой редактор»: прежний путь (D-101) — новый
        // сценарий по умолчанию во вкладке «Конструктора» (D-110).
        if (wizard_.step() != WizardStep::Skill)
            wizard_.back();
        else
            (void)wizard_into_studio(true);
        return std::nullopt;
    }
    if (wizard_button(WizardButton::Editor).contains(p)) {
        // «В редактор» — вкладкой «Конструктора» (D-110).
        (void)wizard_into_studio();
        return std::nullopt;
    }
    if (!wizard_button(WizardButton::Next).contains(p)) return std::nullopt;
    if (!wizard_.last()) {
        wizard_.next();
        return std::nullopt;
    }
    // «Начать»: сценарий мастера — свой, закреплён, и сразу его замер; после
    // замера — откуда открыт мастер: меню (сценарий выбран) или его вкладка
    // «Конструктора».
    if (!wizard_can_start()) return std::nullopt;
    const bool from_studio = wizard_studio_;
    const std::optional<int> id = wizard_into_studio();
    const Scenario* s = id ? find_scenario(profile_, *id) : nullptr;
    if (s == nullptr) return std::nullopt;
    if (!from_studio) {
        panel_ = Panel::None;
        select_pinned(s->id);
    }
    run_scenario_ = s->id;
    return s->stages;
}

void Menu::key_wizard(Key key) {
    switch (key) {
        case Key::Escape: close_wizard(); return;
        case Key::Enter: wizard_.next(); return;
        case Key::Backspace: wizard_.back(); return;
        case Key::Space:
        case Key::R:
        case Key::M:
        case Key::Up:
        case Key::Down:
        case Key::PageUp:
        case Key::PageDown:
        case Key::Left:
        case Key::Right:
        case Key::Home:
        case Key::End:
        case Key::Delete:
        case Key::Tab:
        case Key::Shortcut: return;
    }
}

bool Menu::ai_shown() const {
    return panel_ == Panel::Studio && studio_.studio().scenario() != nullptr &&
           studio_.ai_area().has_value();
}

ScenarioDraft Menu::studio_draft() const {
    const StudioState s = studio_.studio().state();
    return {.name = s.name, .stages = s.stages, .description = s.about.description};
}

void Menu::apply_studio_draft(const ScenarioDraft& d) {
    StudioState s = studio_.studio().state();
    s.name = d.name;
    if (!d.stages.empty()) s.stages = d.stages;
    s.about.description = d.description;
    studio_.studio().apply(s);
}

void Menu::sync_ai_tab() {
    // Разговор — о сценарии вкладки: другая — заново.
    const Scenario* s = studio_.studio().scenario();
    const int id = s != nullptr ? s->id : 0;
    if (id == ai_tab_) return;
    ai_.reset();
    ai_tab_ = id;
}

std::optional<RunPlan> Menu::click_studio(const ClickInput& click) {
    // Окно «Нейросеть» (D-98) ведёт меню: у него разговор с моделью.
    if (const std::optional<Rect> ai = studio_.content_of(DockWindow::Ai);
        ai && ai->contains(click.position) && studio_.studio().scenario() != nullptr) {
        studio_.focus_window(DockWindow::Ai);
        sync_ai_tab();
        if (const std::optional<Rect> area = studio_.ai_area();
            area && click.button == MouseButton::Left) {
            if (const std::optional<ScenarioDraft> d =
                    ai_.click(click.position, studio_draft(), *area))
                apply_studio_draft(*d);
        }
        return std::nullopt;
    }
    // Мимо окна — набор не в его поле.
    ai_.release_focus();
    switch (studio_.click(click)) {
        case StudioAction::None: return std::nullopt;
        case StudioAction::Start:
            // Замер сценария вкладки — его ступени и реплеи (D-95, D-100).
            if (const Scenario* s = studio_.studio().scenario()) {
                run_scenario_ = s->id;
                return s->stages;
            }
            return std::nullopt;
        case StudioAction::Close: close_studio(); return std::nullopt;
        // «Сценарии» (D-110): мастер — поверх меню, итог — вкладкой.
        case StudioAction::Wizard:
            open_wizard();
            wizard_studio_ = true;
            return std::nullopt;
        case StudioAction::Import: requests_.emplace_back(ImportScenario{}); return std::nullopt;
        case StudioAction::Export:
            if (const int id = studio_.lists().selected(); id > 0)
                requests_.emplace_back(ExportScenario{.scenario = id});
            return std::nullopt;
    }
    return std::nullopt;
}

void Menu::open_studio(std::optional<int> id, std::optional<DockWindow> focus) {
    if (id) studio_.studio().open(*id);
    studio_.enter();
    if (focus) studio_.show(*focus);
    panel_ = Panel::Studio;
    sync_ai_tab();
}

void Menu::close_studio() {
    panel_ = Panel::None;
    // Разговор нейросети «Конструктора» — до выхода из него: ждём модель —
    // прервать.
    ai_.close();
    ai_tab_ = 0;
    // Закреплённые могли смениться («Сценарии»: закрепить, удалить).
    selected_ = std::clamp(profile_.selected, 0, pins());
    if (const Scenario* s = studio_.studio().scenario()) select_pinned(s->id);
    show_row(selected_);
}

void Menu::click_settings(Vec2 p) {
    constexpr std::array<std::pair<int, SettingRow>, 2> kSteppers{{
        {kSettingsAverageRow, SettingRow::AverageRuns},
        {kSettingsSensitivityRow, SettingRow::Sensitivity},
    }};
    for (const auto& [row, setting] : kSteppers) {
        if (settings_minus(row).contains(p)) {
            step_setting(profile_.settings, setting, -1);
            requests_.emplace_back(SaveProfile{});
            return;
        }
        if (settings_plus(row).contains(p)) {
            step_setting(profile_.settings, setting, 1);
            requests_.emplace_back(SaveProfile{});
            return;
        }
    }
    Settings& s = profile_.settings;
    if (settings_toggle(kSettingsSoundRow).contains(p)) {
        s.sound = !s.sound;
        requests_.emplace_back(SaveProfile{});
    } else if (settings_theme_edit().contains(p)) {
        requests_.emplace_back(EditTheme{});
    } else if (settings_theme_cycle().contains(p)) {
        requests_.emplace_back(NextTheme{});
    } else if (settings_toggle(kSettingsFontRow).contains(p)) {
        s.font = (s.font + 1) % kFontCount;
        requests_.emplace_back(SaveProfile{});
    } else if (settings_toggle(kSettingsLanguageRow).contains(p)) {
        requests_.emplace_back(NextLanguage{});
    } else if (settings_toggle(kSettingsMenuEffectsRow).contains(p)) {
        s.menu_effects = !s.menu_effects;
        requests_.emplace_back(SaveProfile{});
    } else if (settings_toggle(kSettingsTexturesRow).contains(p)) {
        // Узоры 3D-сцен по кругу (D-104): полигон, неон, минимализм, без.
        s.textures = next_texture_set(s.textures);
        requests_.emplace_back(SaveProfile{});
    } else if (settings_toggle(kSettingsHudRow).contains(p)) {
        s.hud = !s.hud;
        requests_.emplace_back(SaveProfile{});
    } else if (settings_toggle(kSettingsReplaysRow).contains(p)) {
        s.replays = !s.replays;
        requests_.emplace_back(SaveProfile{});
    } else if (settings_toggle(kSettingsOpenFolderRow).contains(p)) {
        requests_.emplace_back(OpenDataFolder{});
    } else if (settings_toggle(kSettingsChooseFolderRow).contains(p)) {
        requests_.emplace_back(ChooseDataFolder{});
    } else if (settings_import().contains(p)) {
        requests_.emplace_back(ImportScenario{});
    } else if (settings_builtins().contains(p)) {
        // Встроенные, которых в списке нет, — из каталога (D-105):
        // «Предустановленные» «Конструктора» (D-110).
        open_studio(std::nullopt, DockWindow::Presets);
    } else if (settings_hardware_calibrate().contains(p)) {
        // Калибровка (D-89): новый набор — с чистого листа.
        calibration_ = {};
        shot_visible_.clear();
        shot_frames_.clear();
        set_sensor_result(std::nullopt, 0, 0);
        panel_ = Panel::Calibration;
    } else if (settings_hardware_cycle().contains(p)) {
        requests_.emplace_back(NextHardware{});
    } else if (settings_reset().contains(p)) {
        reset_settings(profile_.settings);
        requests_.emplace_back(SaveProfile{});
    } else if (!settings_panel().contains(p)) {
        panel_ = Panel::None;
    }
}

std::optional<RunPlan> Menu::click(const ClickInput& click) {
    // Плашки «Выйти?» (D-62) и «Начать новую серию?» (D-88): щелчок любой
    // кнопкой — обратно, дальше не идёт.
    if (quit_asked_ || series_asked_) {
        quit_asked_ = false;
        series_asked_ = false;
        return std::nullopt;
    }
    // «Конструктор» (D-110) — свой разбор кнопок мыши.
    if (panel_ == Panel::Studio && !tutorial_) return click_studio(click);
    // Правая кнопка над меню без панелей — меню строки (D-109).
    if (click.button == MouseButton::Right && panel_ == Panel::None && !tutorial_) {
        right_click_list(click);
        return std::nullopt;
    }
    // Меню читает только ЛКМ, как образец.
    if (click.button != MouseButton::Left) return std::nullopt;
    const Vec2 p = click.position;
    // Туториал — прежде всего: щелчок листает, на последнем шаге закрывает.
    if (tutorial_) {
        if (++tutorial_step_ >= kTutorialSteps) close_tutorial();
        return std::nullopt;
    }
    // Меню строки — поверх меню: дальше щелчок не идёт.
    if (row_menu_) {
        click_row_menu(p);
        return std::nullopt;
    }
    switch (panel_) {
        case Panel::Help: click_help(p); return std::nullopt;
        case Panel::Scenario: click_page(p); return std::nullopt;
        case Panel::Achievements:
            // Любой щелчок закрывает и дальше не идёт: набор под панелью не
            // выбирается.
            panel_ = Panel::None;
            return std::nullopt;
        case Panel::History: click_history(p); return std::nullopt;
        case Panel::Profiles:
            for (int n = 1; n <= kProfileCount; ++n) {
                if (profile_row(n).contains(p)) {
                    if (n != profile_number_) requests_.emplace_back(SwitchProfile{.number = n});
                    return std::nullopt;
                }
            }
            if (!profiles_panel().contains(p)) panel_ = Panel::None;
            return std::nullopt;
        case Panel::Settings: click_settings(p); return std::nullopt;
        case Panel::Wizard: return click_wizard(p);
        case Panel::ThemeEditor: click_theme_editor(p); return std::nullopt;
        case Panel::Calibration: click_calibration(p); return std::nullopt;
        case Panel::Health: click_health(p); return std::nullopt;
        case Panel::HealthSurvey: click_survey(p); return std::nullopt;
        case Panel::Studio: return std::nullopt;
        case Panel::None: break;
    }
    constexpr std::array<std::pair<MiniButton, Panel>, 6> kOpens{{
        {MiniButton::Help, Panel::Help},
        {MiniButton::Settings, Panel::Settings},
        {MiniButton::Achievements, Panel::Achievements},
        {MiniButton::History, Panel::History},
        {MiniButton::Profile, Panel::Profiles},
        {MiniButton::Health, Panel::Health},
    }};
    for (const auto& [button, panel] : kOpens) {
        if (mini_button(button).contains(p)) {
            panel_ = panel;
            // Открытая заново — с начала: справка — сверху, «История» — с
            // замеров, свежих.
            help_scroll_ = 0;
            history_sets_ = false;
            history_scroll_ = 0;
            return std::nullopt;
        }
    }
    // «Конструктор» (D-109) — под списком, вне прокрутки: вкладки — как
    // были.
    if (kMenuStudio.contains(p)) {
        open_studio(std::nullopt);
        return std::nullopt;
    }
    if (auto started = click_list(click)) return *started;
    // Рекорд на плашке — страница сценария (D-90); у «Нового сценария»
    // рекорда нет.
    if (selected() < pins() && plate_record().contains(p)) {
        open_page(selected());
        return std::nullopt;
    }
    if (kPlate.contains(p)) return start_selected();
    // Щелчок по пустому месту — эффекты меню вкл./выкл., как строка
    // настроек (D-47).
    profile_.settings.menu_effects = !profile_.settings.menu_effects;
    requests_.emplace_back(SaveProfile{});
    return std::nullopt;
}

std::optional<std::optional<RunPlan>> Menu::click_list(const ClickInput& click) {
    const Vec2 p = click.position;
    const Nanoseconds since = since_entered(click.time);
    const int scenarios = pins();
    // Фильтр (D-102): следующий по кругу, список — с начала, выбранный —
    // на виду, если подходит.
    if (kMenuFilter.contains(p)) {
        filter_ = next_filter(pinned_scenarios(profile_), filter_);
        list_scroll_ = 0;
        show_row(selected());
        return std::optional<RunPlan>{};
    }
    const std::vector<int> items = list_items();
    const int rows = std::min(kMenuRows, static_cast<int>(items.size()) - list_scroll_);
    for (int i = 0; i < rows; ++i) {
        if (!menu_row(i, since).contains(p)) continue;
        const int index = list_scroll_ + i;
        const int at = items.at(static_cast<std::size_t>(index));
        // «+ Из каталога» — «Предустановленные» «Конструктора» (D-105,
        // D-110).
        if (at > scenarios) {
            open_studio(std::nullopt, DockWindow::Presets);
            return std::optional<RunPlan>{};
        }
        // «✎» — вкладка своего сценария в «Конструкторе» (D-110), «★» — его
        // страница (D-90); строка: невыбранная — выбрать, выбранная — замер,
        // у «Нового сценария» — мастер (D-70, D-101).
        if (at < scenarios && menu_row_page(i, since).contains(p)) {
            open_page(at);
            return std::optional<RunPlan>{};
        }
        if (const Scenario* own = row_scenario(at);
            own != nullptr && own->id > 0 && menu_row_edit(i, since).contains(p)) {
            select(at);
            open_studio(own->id);
            return std::optional<RunPlan>{};
        }
        if (at != selected()) {
            select(at);
            return std::optional<RunPlan>{};
        }
        return start_selected();
    }
    const Rect track = menu_track();
    if (list_rows() > kMenuRows && track.contains(p)) {
        const double share = (p.y - track.y1) / (track.y2 - track.y1);
        const int top = static_cast<int>(std::lround(share * (list_rows() - kMenuRows)));
        scroll_menu(top - list_scroll_);
        return std::optional<RunPlan>{};
    }
    return std::nullopt;
}

void Menu::right_click_list(const ClickInput& click) {
    row_menu_.reset();
    const Nanoseconds since = since_entered(click.time);
    const std::vector<int> items = list_items();
    const int rows = std::min(kMenuRows, static_cast<int>(items.size()) - list_scroll_);
    for (int i = 0; i < rows; ++i) {
        if (!menu_row(i, since).contains(click.position)) continue;
        const int at = items.at(static_cast<std::size_t>(list_scroll_ + i));
        // «Новый сценарий» и «+ Из каталога» — не закреплённые: меню нет.
        if (at >= pins()) return;
        select(at);
        row_menu_ = RowMenu{.row = at, .at = click.position};
        return;
    }
}

bool Menu::row_command_enabled(RowCommand c) const {
    if (!row_menu_) return false;
    switch (c) {
        case RowCommand::Up: return row_menu_->row > 0;
        case RowCommand::Down: return row_menu_->row + 1 < pins();
        case RowCommand::Unpin:
        case RowCommand::Studio: return true;
    }
    return false;
}

void Menu::click_row_menu(Vec2 p) {
    const RowMenu menu = *row_menu_;
    for (int i = 0; i < kRowCommands; ++i) {
        if (!row_menu_item(menu.at, i).contains(p)) continue;
        const auto c = static_cast<RowCommand>(i);
        if (!row_command_enabled(c)) return;
        row_menu_.reset();
        run_row_command(c, menu.row);
        return;
    }
    row_menu_.reset();
}

void Menu::run_row_command(RowCommand c, int row) {
    const Scenario* s = row_scenario(row);
    if (s == nullptr) return;
    const int id = s->id;
    switch (c) {
        case RowCommand::Unpin: unpin(profile_, id); break;
        case RowCommand::Up: move_pinned(profile_, id, -1); break;
        case RowCommand::Down: move_pinned(profile_, id, 1); break;
        case RowCommand::Studio:
            // Свой — его вкладкой; предустановленный не правится (D-109) —
            // его запись в «Предустановленных», оттуда — копией.
            if (id > 0) {
                open_studio(id);
            } else {
                open_studio(std::nullopt, DockWindow::Presets);
                studio_.lists().show_entry(preset_entry(id).value_or(0));
            }
            return;
    }
    requests_.emplace_back(SaveProfile{});
    // Порядок сменился: выбран — тот же сценарий, если он закреплён.
    selected_ = std::clamp(profile_.selected, 0, pins());
    show_row(selected_);
}

void Menu::scroll_help(int lines) {
    help_scroll_ = std::clamp(help_scroll_ + lines, 0, kHelpMaxScroll);
}

void Menu::scroll_list(int rows) {
    if (panel_ == Panel::Scenario) {
        const auto runs = static_cast<int>(page_runs().size());
        page_scroll_ = std::clamp(page_scroll_ + rows, 0, std::max(0, runs - kPageRows));
    } else if (panel_ == Panel::History) {
        const auto total = static_cast<int>(
            history_sets_ ? all_combo_stats(profile_.runs, profile_.settings.average_runs).size()
                          : profile_.runs.size());
        history_scroll_ = std::clamp(history_scroll_ + rows, 0, std::max(0, total - kHistoryRows));
    }
}

int Menu::list_page() const {
    return panel_ == Panel::Scenario ? kPageRows : kHistoryRows;
}

void Menu::open_health() {
    panel_ = Panel::Health;
    series_asked_ = false;
}

void Menu::start_health(std::optional<HealthSurvey> survey) {
    requests_.emplace_back(StartHealth{.protocol = health_protocol(), .survey = survey});
    // После замера — снова «Здоровье», с оценкой его сессии.
    panel_ = Panel::Health;
}

void Menu::click_health(Vec2 p) {
    for (int tab = 0; tab < 2; ++tab) {
        if (health_tab(tab).contains(p)) {
            health_long_ = tab == 1;
            return;
        }
    }
    Settings& s = profile_.settings;
    if (health_start().contains(p)) {
        // Опрос включён — сперва он (D-96), ответы — с чистого листа.
        if (s.health_survey) {
            survey_ = {};
            panel_ = Panel::HealthSurvey;
        } else {
            start_health(std::nullopt);
        }
        return;
    }
    if (health_survey_toggle().contains(p)) {
        s.health_survey = !s.health_survey;
        requests_.emplace_back(SaveProfile{});
        return;
    }
    if (health_new_series().contains(p)) {
        series_asked_ = true;
        return;
    }
    // Год рождения (D-88): −10, −1, +1, +10, «Убрать»; не указан — первый
    // шаг ставит 1990.
    constexpr std::array<int, kBirthButtons - 1> kSteps{-10, -1, 1, 10};
    constexpr int kFirstYear = 1990;
    for (int i = 0; i < kBirthButtons; ++i) {
        if (!health_birth(i).contains(p)) continue;
        if (i == kBirthButtons - 1) {
            s.birth_year = 0;
        } else {
            const int year = s.birth_year == 0
                                 ? kFirstYear
                                 : s.birth_year + kSteps.at(static_cast<std::size_t>(i));
            // Не позже, чем за пять лет до сегодня: справка — о взрослых.
            constexpr int kMinAge = 5;
            s.birth_year =
                std::clamp(year, kMinBirthYear, std::max(kMinBirthYear, today_.year - kMinAge));
        }
        requests_.emplace_back(SaveProfile{});
        return;
    }
    if (!health_panel().contains(p)) panel_ = Panel::None;
}

void Menu::click_survey(Vec2 p) {
    // Сон — шагом полчаса 0–14 ч, сонливость — 1–9; без ответа первый шаг
    // ставит 7 ч и 3.
    constexpr double kSleepStep = 0.5;
    constexpr double kMaxSleep = 14.0;
    constexpr double kFirstSleep = 7.0;
    constexpr int kFirstSleepiness = 3;
    for (const int step : {-1, 1}) {
        if ((step < 0 ? survey_minus(0) : survey_plus(0)).contains(p)) {
            survey_.sleep_hours =
                survey_.sleep_hours
                    ? std::clamp(*survey_.sleep_hours + step * kSleepStep, 0.0, kMaxSleep)
                    : kFirstSleep;
            return;
        }
        if ((step < 0 ? survey_minus(1) : survey_plus(1)).contains(p)) {
            survey_.sleepiness = survey_.sleepiness ? std::clamp(*survey_.sleepiness + step,
                                                                 kSleepinessMin, kSleepinessMax)
                                                    : kFirstSleepiness;
            return;
        }
    }
    if (survey_row(2).contains(p)) survey_.caffeine = !survey_.caffeine;
    if (survey_row(3).contains(p)) survey_.alcohol = !survey_.alcohol;
    if (survey_row(4).contains(p)) survey_.unwell = !survey_.unwell;
    if (survey_button(0).contains(p)) start_health(survey_);
    if (survey_button(1).contains(p)) start_health(std::nullopt);
}

void Menu::refresh_health() const {
    const HealthProtocol protocol = health_protocol();
    const int series = profile_.settings.health_series;
    const int day = day_number(today_);
    const std::size_t count = profile_.health.size();
    // Последняя сессия — в ключе: другая папка с тем же числом сессий —
    // другие данные.
    const LocalTime last = profile_.health.empty() ? LocalTime{} : profile_.health.back().when;
    const HealthCache& c = health_cache_;
    if (health_cached_ && c.protocol == protocol && c.series == series && c.count == count &&
        c.day == day && c.last == last)
        return;
    HealthCache cache;
    cache.protocol = protocol;
    cache.series = series;
    cache.count = count;
    cache.day = day;
    cache.last = last;
    cache.sessions = series_sessions(profile_.health, series, protocol);
    // Бутстреп тренда — с началом по данным: та же история — та же оценка.
    EngineRandom rng(static_cast<std::uint64_t>(count) * 7919U + static_cast<std::uint64_t>(day));
    cache.report = assess_series(cache.sessions, today_, rng);
    health_cache_ = std::move(cache);
    health_cached_ = true;
}

const std::vector<HealthSession>& Menu::health_sessions() const {
    refresh_health();
    return health_cache_.sessions;
}

const HealthReport& Menu::health_report() const {
    refresh_health();
    return health_cache_.report;
}

bool Menu::health_key_changed() const {
    if (health_key_.empty()) return false;
    const HealthSession* last = nullptr;
    for (const HealthSession& s : profile_.health)
        if (s.series == profile_.settings.health_series) last = &s;
    return last != nullptr && last->hardware != health_key_;
}

bool Menu::import_scenario(Scenario scenario) {
    std::vector<Scenario>& list = profile_.scenarios;
    if (static_cast<int>(list.size()) >= kMaxScenarios) return false;
    scenario.id = 0;
    scenario.builtin.reset();
    // Имя — без повтора и среди предустановленных (D-109).
    scenario.name = free_name(profile_, scenario.name);
    list.push_back(std::move(scenario));
    number_scenarios(list);
    // Загруженный — свой, закреплён и выбран (D-109).
    const int id = list.back().id;
    pin(profile_, id);
    select_pinned(id);
    requests_.emplace_back(SaveProfile{});
    // «Загрузить» в «Конструкторе» (D-110) — сразу вкладкой.
    if (panel_ == Panel::Studio) studio_.studio().open(id);
    return true;
}

void Menu::open_page(int index) {
    const Scenario* s = row_scenario(index);
    if (s == nullptr) return;
    select(index);
    page_ = s->id;
    page_scroll_ = 0;
    page_set_ = 0;
    page_favorites_ = false;
    panel_ = Panel::Scenario;
}

MeasureOptions Menu::page_options() const {
    const Scenario* s = find_scenario(profile_, page_);
    if (s == nullptr) return {};
    const std::vector<MeasureOptions> sets = scenario_sets(*s);
    if (sets.empty()) return {};
    return sets.at(
        static_cast<std::size_t>(std::clamp(page_set_, 0, static_cast<int>(sets.size()) - 1)));
}

ScenarioReplays Menu::page_replays() const {
    if (shelf_ == nullptr || find_scenario(profile_, page_) == nullptr) return {};
    return shelf_->replays_of(page_);
}

std::vector<std::size_t> Menu::page_runs() const {
    if (find_scenario(profile_, page_) == nullptr) return {};
    // «Избранные» — и прежних параметров сценария (D-95).
    if (page_favorites_) return favorite_runs(profile_.runs, page_replays());
    return combo_runs(profile_.runs, page_options());
}

void Menu::click_page(Vec2 p) {
    Scenario* found = find_scenario(profile_, page_);
    if (found == nullptr) {
        panel_ = Panel::None;
        return;
    }
    Scenario& sc = *found;
    // «▶» — реплей рекорда сценария: есть ли он, знает программа (D-39).
    const MeasureOptions options = page_options();
    // «Экспорт» — у своего (D-109): предустановленный — в программе.
    if (sc.id > 0 && page_export().contains(p)) {
        requests_.emplace_back(ExportScenario{.scenario = sc.id});
        return;
    }
    // Наборы составного сценария (D-97): «◀»/«▶» — по кругу.
    if (const auto sets = static_cast<int>(scenario_sets(sc).size()); sets > 1) {
        for (const int step : {-1, 1}) {
            if (!(step < 0 ? page_set_prev() : page_set_next()).contains(p)) continue;
            page_set_ = (page_set_ + step + sets) % sets;
            page_scroll_ = 0;
            return;
        }
    }
    if (page_replay().contains(p)) {
        if (combo_stats(profile_.runs, options, profile_.settings.average_runs).best)
            requests_.emplace_back(PlayReplay{options});
        return;
    }
    // Реплеи сценария (D-95): «Все» и «Избранные», «▶» и «☆/★» у замера с
    // реплеем, «Хранить последних».
    for (int tab = 0; tab < 2; ++tab) {
        if (page_filter(tab).contains(p)) {
            page_favorites_ = tab == 1;
            page_scroll_ = 0;
            return;
        }
    }
    const std::vector<std::size_t> runs = page_runs();
    const ScenarioReplays replays = page_replays();
    const auto shown = static_cast<int>(runs.size()) - page_scroll_;
    for (int i = 0; i < std::min(kPageRows, shown); ++i) {
        const int at = page_scroll_ + i;
        const LocalTime& when = profile_.runs.at(runs.at(static_cast<std::size_t>(at))).when;
        if (replays.find(when) == nullptr) continue;
        if (page_run_play(i).contains(p)) {
            requests_.emplace_back(PlayRunReplay{.scenario = sc.id, .when = when});
            return;
        }
        if (page_run_star(i).contains(p)) {
            requests_.emplace_back(
                ToggleFavorite{.scenario = sc.id, .when = when, .keep = sc.keep});
            return;
        }
    }
    for (const int step : {-1, 1}) {
        if (!(step < 0 ? page_keep_minus() : page_keep_plus()).contains(p)) continue;
        const int keep = std::clamp(sc.keep + step * kReplayKeepStep, 0, kMaxReplayKeep);
        if (keep != sc.keep) {
            sc.keep = keep;
            requests_.emplace_back(SaveProfile{});
            requests_.emplace_back(KeepReplays{.scenario = sc.id, .keep = keep});
        }
        return;
    }
    // Мимо панели — в меню; сценарий под панелью не выбирается.
    if (!page_panel().contains(p)) panel_ = Panel::None;
}

void Menu::click_history(Vec2 p) {
    for (int tab = 0; tab < 2; ++tab) {
        if (history_tab(tab).contains(p)) {
            history_sets_ = tab == 1;
            history_scroll_ = 0;
            return;
        }
    }
    if (history_export().contains(p)) {
        requests_.emplace_back(ExportHistory{});
        return;
    }
    // «Все наборы» (D-90): строка — реплей рекорда набора, как прежде в
    // «Рекордах»; наборы — свежие сверху (core/records.h).
    if (history_sets_) {
        const std::vector<ComboStats> all =
            all_combo_stats(profile_.runs, profile_.settings.average_runs);
        const int rows = std::min(kHistoryRows, static_cast<int>(all.size()) - history_scroll_);
        for (int i = 0; i < rows; ++i) {
            if (history_row(i).contains(p)) {
                const int at = history_scroll_ + i;
                requests_.emplace_back(PlayReplay{all.at(static_cast<std::size_t>(at)).options});
                return;
            }
        }
    }
    if (!history_panel().contains(p)) panel_ = Panel::None;
}

void Menu::scroll_help_to(double y) {
    const Rect track = help_track();
    const double share = (y - track.y1) / (track.y2 - track.y1);
    help_scroll_ =
        std::clamp(static_cast<int>(std::lround(share * kHelpMaxScroll)), 0, kHelpMaxScroll);
}

void Menu::click_help(Vec2 p) {
    if (help_track().contains(p)) {
        // Полоса прокрутки: место щелчка — место в справке; дальше ползунок
        // тянется за курсором, пока ЛКМ зажата.
        scroll_help_to(p.y);
        dragging_help_ = true;
    } else if (!help_panel().contains(p)) {
        panel_ = Panel::None;
    }
}

void Menu::open_theme_editor(const Theme& theme, std::string base, std::string name,
                             bool new_file) {
    editor_.open(theme, std::move(base), std::move(name), new_file);
    dragging_channel_ = -1;
    panel_ = Panel::ThemeEditor;
}

void Menu::set_channel_at(int channel, double x) {
    const Rect s = theme_editor_slider(channel);
    const double share = (x - s.x1) / (s.x2 - s.x1);
    editor_.set_channel(channel, static_cast<int>(std::lround(share * 255)));
}

void Menu::click_theme_editor(Vec2 p) {
    for (int c = 0; c < kColorChannels; ++c) {
        if (theme_editor_slider(c).contains(p)) {
            // Место щелчка — значение; дальше ползунок — за курсором, пока
            // ЛКМ зажата.
            set_channel_at(c, p.x);
            dragging_channel_ = c;
            return;
        }
    }
    for (int i = 0; i < kEditorRows; ++i) {
        if (theme_editor_row(i).contains(p)) {
            editor_.select(editor_.scroll() + i);
            return;
        }
    }
    if (theme_editor_track().contains(p)) {
        const Rect t = theme_editor_track();
        const double share = (p.y - t.y1) / (t.y2 - t.y1);
        editor_.scroll_by(static_cast<int>(std::lround(share * kEditorMaxScroll)) -
                          editor_.scroll());
    } else if (theme_editor_reset().contains(p)) {
        editor_.reset_role();
    } else if (theme_editor_save().contains(p)) {
        // Не менялось — и писать нечего; новая тема из встроенной — копия.
        // Редактор закроет запись (theme_saved): не записалась — правки на
        // месте, можно повторить (D-51).
        if (editor_.changed() || editor_.new_file())
            requests_.emplace_back(SaveTheme{
                .name = editor_.name(), .theme = editor_.theme(), .base = editor_.base()});
        else
            panel_ = Panel::Settings;
    } else if (theme_editor_cancel().contains(p)) {
        panel_ = Panel::Settings;
    }
    // Мимо панели — ничего: правки не теряются от случайного щелчка.
}

void Menu::drag(Vec2 cursor, bool left_held) {
    cursor_ = cursor;
    // Разделитель окон «Конструктора» — за курсором, пока ЛКМ зажата;
    // нейросеть — о сценарии вкладки.
    if (panel_ == Panel::Studio) {
        studio_.drag(cursor, left_held);
        sync_ai_tab();
    }
    // ЛКМ отпущена или панель закрыта — тянуть нечего.
    if (!left_held || panel_ != Panel::Help) dragging_help_ = false;
    if (!left_held || panel_ != Panel::ThemeEditor) dragging_channel_ = -1;
    if (dragging_help_) scroll_help_to(cursor.y);
    if (dragging_channel_ >= 0) set_channel_at(dragging_channel_, cursor.x);
}

void Menu::wheel_theme_editor(int notches) {
    if (theme_editor_list().contains(cursor_)) {
        editor_.scroll_by(-3 * notches);
        return;
    }
    for (int c = 0; c < kColorChannels; ++c) {
        const Rect label = theme_editor_label(c);
        const Rect slider = theme_editor_slider(c);
        if (label.contains(cursor_) || slider.contains(cursor_)) {
            editor_.set_channel(c, editor_.channel(c) + notches);
            return;
        }
    }
}

void Menu::wheel(const WheelInput& wheel) {
    if (tutorial_ || quit_asked_) return;
    // От себя — вверх и больше.
    const auto notches = static_cast<int>(std::lround(wheel.y));
    if (panel_ == Panel::Studio) {
        studio_.wheel(wheel);
        return;
    }
    if (panel_ == Panel::ThemeEditor) {
        wheel_theme_editor(notches);
        return;
    }
    // Списки — по замеру и набору на щелчок колёсика.
    if (panel_ == Panel::Scenario || panel_ == Panel::History) {
        scroll_list(-notches);
        return;
    }
    // Список сценариев — по строке на щелчок колёсика (D-65).
    if (panel_ == Panel::None) {
        row_menu_.reset();
        scroll_menu(-notches);
        return;
    }
    if (panel_ != Panel::Help) return;
    // Щелчок колёсика — три строки.
    constexpr int kLinesPerNotch = 3;
    scroll_help(-static_cast<int>(std::lround(wheel.y * kLinesPerNotch)));
}

void Menu::key_theme_editor(Key key) {
    switch (key) {
        case Key::Up: editor_.select(editor_.selected() - 1); return;
        case Key::Down: editor_.select(editor_.selected() + 1); return;
        case Key::PageUp: editor_.select(editor_.selected() - kEditorRows); return;
        case Key::PageDown: editor_.select(editor_.selected() + kEditorRows); return;
        // Esc — к настройкам без записи.
        case Key::Escape: panel_ = Panel::Settings; return;
        case Key::Space:
        case Key::R:
        case Key::M:
        case Key::Enter:
        case Key::Backspace:
        case Key::Left:
        case Key::Right:
        case Key::Home:
        case Key::End:
        case Key::Delete:
        case Key::Tab:
        case Key::Shortcut: return;
    }
}

void Menu::text(const TextInput& text) {
    if (!wants_text()) return;
    if (panel_ == Panel::Studio) {
        if (studio_.focus() == DockWindow::Ai && ai_.field() != AiField::None)
            ai_.text(text.text);
        else
            studio_.text(text);
        return;
    }
    if (panel_ == Panel::Calibration) calibration_.name = append_name(calibration_.name, text.text);
}

void Menu::key(const KeyInput& key) {
    // Плашка «Начать новую серию?» (D-88): Enter — новая, Esc — прежняя.
    if (series_asked_) {
        if (key.key == Key::Enter) {
            profile_.settings.health_series =
                std::min(profile_.settings.health_series + 1, kMaxHealthSeries);
            requests_.emplace_back(SaveProfile{});
        }
        if (key.key == Key::Enter || key.key == Key::Escape) series_asked_ = false;
        return;
    }
    if (panel_ == Panel::Studio && !tutorial_) {
        // Набор в поле окна «Нейросеть» — его клавиши.
        if (studio_.focus() == DockWindow::Ai && ai_.field() != AiField::None &&
            ai_.key(key.key, studio_draft()))
            return;
        if (studio_.key(key) == StudioAction::Close) close_studio();
        return;
    }
    // Опрос: Esc — назад к «Здоровью».
    if (panel_ == Panel::HealthSurvey && !tutorial_ && key.key == Key::Escape) {
        panel_ = Panel::Health;
        return;
    }
    if (panel_ == Panel::Wizard && !tutorial_) {
        key_wizard(key.key);
        return;
    }
    if (panel_ == Panel::ThemeEditor && !tutorial_) {
        key_theme_editor(key.key);
        return;
    }
    if (panel_ == Panel::Calibration && !tutorial_) {
        key_calibration(key.key);
        return;
    }
    if (panel_ == Panel::Help && !tutorial_) {
        switch (key.key) {
            case Key::Up: scroll_help(-1); return;
            case Key::Down: scroll_help(1); return;
            case Key::PageUp: scroll_help(-kHelpVisibleLines); return;
            case Key::PageDown: scroll_help(kHelpVisibleLines); return;
            case Key::Escape:
            case Key::Space:
            case Key::R:
            case Key::M:
            case Key::Enter:
            case Key::Backspace:
            case Key::Left:
            case Key::Right:
            case Key::Home:
            case Key::End:
            case Key::Delete:
            case Key::Tab:
            case Key::Shortcut: break;
        }
    }
    if ((panel_ == Panel::Scenario || panel_ == Panel::History) && !tutorial_) {
        const int page = list_page();
        switch (key.key) {
            case Key::Up: scroll_list(-1); return;
            case Key::Down: scroll_list(1); return;
            case Key::PageUp: scroll_list(-page); return;
            case Key::PageDown: scroll_list(page); return;
            case Key::Escape:
            case Key::Space:
            case Key::R:
            case Key::M:
            case Key::Enter:
            case Key::Backspace:
            case Key::Left:
            case Key::Right:
            case Key::Home:
            case Key::End:
            case Key::Delete:
            case Key::Tab:
            case Key::Shortcut: break;
        }
    }
    // Меню строки (D-109): клавиша его закрывает, Esc — только его.
    if (row_menu_) {
        row_menu_.reset();
        if (key.key == Key::Escape) return;
    }
    // Плашка «Выйти?» (D-62): Enter — выход, Esc — обратно в меню, прочие
    // клавиши — ничего.
    if (quit_asked_) {
        if (key.key == Key::Enter) requests_.emplace_back(Quit{});
        if (key.key == Key::Enter || key.key == Key::Escape) quit_asked_ = false;
        return;
    }
    // Список сценариев листается, как «История» (D-65).
    if (panel_ == Panel::None && !tutorial_) {
        switch (key.key) {
            case Key::Up: scroll_menu(-1); return;
            case Key::Down: scroll_menu(1); return;
            case Key::PageUp: scroll_menu(-kMenuRows); return;
            case Key::PageDown: scroll_menu(kMenuRows); return;
            case Key::Escape:
            case Key::Space:
            case Key::R:
            case Key::M:
            case Key::Enter:
            case Key::Backspace:
            case Key::Left:
            case Key::Right:
            case Key::Home:
            case Key::End:
            case Key::Delete:
            case Key::Tab:
            case Key::Shortcut: break;
        }
    }
    if (key.key != Key::Escape) return;
    // Esc в меню без панелей и туториала — спросить о выходе (D-62).
    if (panel_ == Panel::None && !tutorial_) {
        quit_asked_ = true;
        return;
    }
    panel_ = Panel::None;
    // Туториал по Esc пропускается и помечается просмотренным.
    if (tutorial_) close_tutorial();
}

std::vector<MenuRequest> Menu::take_requests() {
    for (AiPanel::Request& r : ai_.take_requests())
        std::visit([&](auto& request) { requests_.emplace_back(std::move(request)); }, r);
    for (StudioScreenRequest& r : studio_.take_requests())
        std::visit([&](auto& request) { requests_.emplace_back(std::move(request)); }, r);
    return std::exchange(requests_, {});
}

}  // namespace aim::core
