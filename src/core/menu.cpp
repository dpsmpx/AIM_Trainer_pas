#include "core/menu.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "core/help.h"
#include "core/profile_file.h"
#include "core/records.h"

namespace aim::core {

Menu::Menu(Profile& profile, int profile_number, bool show_tutorial)
    : profile_(profile),
      profile_number_(profile_number),
      tutorial_(show_tutorial),
      selected_(std::clamp(profile.preset, 0, kMenuItems - 1)) {}

void Menu::enter(Nanoseconds now) {
    entered_at_ = now;
    quit_asked_ = false;
}

void Menu::hover(Vec2 cursor, Nanoseconds now) {
    if (tutorial_ || panel_ != Panel::None || quit_asked_) return;
    for (int i = 0; i < kMenuItems; ++i) {
        if (preset_button(i, since_entered(now)).contains(cursor)) {
            selected_ = i;
            return;
        }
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
    selected_ = std::clamp(profile_.preset, 0, kMenuItems - 1);
}

void Menu::close_tutorial() {
    tutorial_ = false;
    profile_.tutorial_seen = true;
    requests_.emplace_back(SaveProfile{});
}

MeasureOptions Menu::start_selected() {
    if (profile_.preset != selected_) {
        profile_.preset = selected_;
        requests_.emplace_back(SaveProfile{});
    }
    return selected_options(profile_);
}

void Menu::click_settings(Vec2 p) {
    constexpr std::array<std::pair<int, SettingRow>, 5> kSteppers{{
        {kSettingsSizeRow, SettingRow::TargetSize},
        {kSettingsLifetimeRow, SettingRow::Lifetime},
        {kSettingsLivesRow, SettingRow::Lives},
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
    if (settings_toggle(kSettingsEndingRow).contains(p)) {
        s.preset.ending = s.preset.ending == Ending::Lives ? Ending::Time : Ending::Lives;
        requests_.emplace_back(SaveProfile{});
    } else if (settings_toggle(kSettingsSoundRow).contains(p)) {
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
    } else if (settings_reset().contains(p)) {
        reset_settings(profile_.settings);
        requests_.emplace_back(SaveProfile{});
    } else if (!settings_panel().contains(p)) {
        panel_ = Panel::None;
    }
}

std::optional<MeasureOptions> Menu::click(const ClickInput& click) {
    // Плашка «Выйти?» (D-62): щелчок любой кнопкой — обратно в меню, дальше
    // не идёт.
    if (quit_asked_) {
        quit_asked_ = false;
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
    switch (panel_) {
        case Panel::Help: click_help(p); return std::nullopt;
        case Panel::Records: click_records(p); return std::nullopt;
        case Panel::Achievements:
            // Любой щелчок закрывает и дальше не идёт: набор под панелью не
            // выбирается.
            panel_ = Panel::None;
            return std::nullopt;
        case Panel::History:
            if (history_export().contains(p))
                requests_.emplace_back(ExportHistory{});
            else if (!history_panel().contains(p))
                panel_ = Panel::None;
            return std::nullopt;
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
        case Panel::Constructor: return click_constructor(p);
        case Panel::ThemeEditor: click_theme_editor(p); return std::nullopt;
        case Panel::None: break;
    }
    constexpr std::array<std::pair<MiniButton, Panel>, 6> kOpens{{
        {MiniButton::Help, Panel::Help},
        {MiniButton::Settings, Panel::Settings},
        {MiniButton::Records, Panel::Records},
        {MiniButton::Achievements, Panel::Achievements},
        {MiniButton::History, Panel::History},
        {MiniButton::Profile, Panel::Profiles},
    }};
    for (const auto& [button, panel] : kOpens) {
        if (mini_button(button).contains(p)) {
            panel_ = panel;
            // Открытая заново — с начала: справка — сверху, списки — со
            // свежих.
            help_scroll_ = 0;
            records_scroll_ = 0;
            history_scroll_ = 0;
            return std::nullopt;
        }
    }
    for (int i = 0; i < kMenuItems; ++i) {
        if (preset_button(i, since_entered(click.time)).contains(p)) {
            selected_ = i;
            // «Свой набор» сперва открывает конструктор; набор — сразу замер.
            if (i == kCustomItem) {
                panel_ = Panel::Constructor;
                return std::nullopt;
            }
            return start_selected();
        }
    }
    if (kPlate.contains(p)) return start_selected();
    // Щелчок по пустому месту — эффекты меню вкл./выкл., как строка
    // настроек (D-47).
    profile_.settings.menu_effects = !profile_.settings.menu_effects;
    requests_.emplace_back(SaveProfile{});
    return std::nullopt;
}

void Menu::scroll_help(int lines) {
    help_scroll_ = std::clamp(help_scroll_ + lines, 0, kHelpMaxScroll);
}

void Menu::scroll_list(int rows) {
    if (panel_ == Panel::Records) {
        const auto sets =
            static_cast<int>(all_combo_stats(profile_.runs, profile_.settings.average_runs).size());
        records_scroll_ = std::clamp(records_scroll_ + rows, 0, std::max(0, sets - kRecordsRows));
    } else if (panel_ == Panel::History) {
        const auto runs = static_cast<int>(profile_.runs.size());
        history_scroll_ = std::clamp(history_scroll_ + rows, 0, std::max(0, runs - kHistoryRows));
    }
}

std::optional<MeasureOptions> Menu::click_constructor(Vec2 p) {
    MeasureOptions& o = profile_.custom;
    // Заготовка — набор с общими настройками: только заполняет опции.
    for (int i = 0; i < kPresetCount; ++i) {
        if (constructor_preset(i).contains(p)) {
            o = preset_options(i, profile_.settings.preset);
            requests_.emplace_back(SaveProfile{});
            return std::nullopt;
        }
    }
    // Строки — только те, что относятся к замеру (shown_rows).
    const std::vector<OptionRow> rows = shown_rows(o);
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const OptionRow row = rows.at(static_cast<std::size_t>(r));
        if (!constructor_row(r).contains(p)) continue;
        if (option_toggles(row)) {
            toggle_option(o, row);
        } else if (constructor_minus(r).contains(p)) {
            step_option(o, row, -1);
        } else if (constructor_plus(r).contains(p)) {
            step_option(o, row, 1);
        } else {
            return std::nullopt;
        }
        requests_.emplace_back(SaveProfile{});
        return std::nullopt;
    }
    if (constructor_start().contains(p)) {
        panel_ = Panel::None;
        selected_ = kCustomItem;
        return start_selected();
    }
    if (!constructor_panel().contains(p)) panel_ = Panel::None;
    return std::nullopt;
}

void Menu::click_records(Vec2 p) {
    // Строки — как на панели: наборы истории, свежие сверху (core/records.h).
    const std::vector<ComboStats> all =
        all_combo_stats(profile_.runs, profile_.settings.average_runs);
    const int rows = std::min(kRecordsRows, static_cast<int>(all.size()) - records_scroll_);
    for (int i = 0; i < rows; ++i) {
        if (records_row(i).contains(p)) {
            const auto at = static_cast<std::size_t>(records_scroll_ + i);
            requests_.emplace_back(PlayReplay{all.at(at).options});
            return;
        }
    }
    // Мимо строк — закрыть; набор под панелью не выбирается.
    panel_ = Panel::None;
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
    if (tutorial_) return;
    // От себя — вверх и больше.
    const auto notches = static_cast<int>(std::lround(wheel.y));
    if (panel_ == Panel::ThemeEditor) {
        wheel_theme_editor(notches);
        return;
    }
    // Списки — по набору и замеру на щелчок колёсика.
    if (panel_ == Panel::Records || panel_ == Panel::History) {
        scroll_list(-notches);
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
        case Key::Enter: return;
    }
}

void Menu::key(const KeyInput& key) {
    if (panel_ == Panel::ThemeEditor && !tutorial_) {
        key_theme_editor(key.key);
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
            case Key::Enter: break;
        }
    }
    if ((panel_ == Panel::Records || panel_ == Panel::History) && !tutorial_) {
        const int page = panel_ == Panel::Records ? kRecordsRows : kHistoryRows;
        switch (key.key) {
            case Key::Up: scroll_list(-1); return;
            case Key::Down: scroll_list(1); return;
            case Key::PageUp: scroll_list(-page); return;
            case Key::PageDown: scroll_list(page); return;
            case Key::Escape:
            case Key::Space:
            case Key::R:
            case Key::M:
            case Key::Enter: break;
        }
    }
    // Плашка «Выйти?» (D-62): Enter — выход, Esc — обратно в меню, прочие
    // клавиши — ничего.
    if (quit_asked_) {
        if (key.key == Key::Enter) requests_.emplace_back(Quit{});
        if (key.key == Key::Enter || key.key == Key::Escape) quit_asked_ = false;
        return;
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
    return std::exchange(requests_, {});
}

}  // namespace aim::core
