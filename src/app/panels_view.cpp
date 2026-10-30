#include "app/panels_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "app/draw_util.h"
#include "app/version.h"
#include "core/catalog.h"
#include "core/help.h"
#include "core/lang.h"
#include "core/layout.h"
#include "core/menu.h"
#include "core/records.h"
#include "core/scenario_file.h"
#include "core/scenario_totals.h"
#include "core/theme.h"
#include "core/video.h"
#include "core/wizard.h"
#include "core/wrap.h"

namespace aim::app {

namespace {

using core::Rect;
constexpr int kW = core::kW;
constexpr int kH = core::kH;

// Затемнение под панелью и сама панель с рамкой (роль темы panel_border).
void panel_back(Canvas& c, const core::Theme& th, const Rect& panel) {
    c.fill_round_rect(0, 0, kW, kH, 1, 1, th.dim);
    c.fill_round_rect(panel, 14, 14, th.panel);
    c.stroke_round_rect(panel, 14, 14, {.color = th.panel_border});
}

// Заголовок и подпись панели — строки интерфейса: на языке сейчас (D-54).
void panel_title(Canvas& c, const core::Theme& th, const Rect& panel, int top,
                 std::string_view title) {
    c.text_centered(panel.x1, panel.y1 + top, panel.x2, panel.y1 + top + 34, core::tr(title),
                    kTitle, th.text);
}

void panel_footer(Canvas& c, const core::Theme& th, const Rect& panel, std::string_view text) {
    c.text_centered(panel.x1, panel.y2 - 28, panel.x2, panel.y2 - 6, core::tr(text), kText,
                    th.text_dim);
}

// Образец цвета на шахматке цветов текста и фона: непрозрачность видна.
void color_sample(Canvas& c, const core::Theme& th, const Rect& r, core::Rgba color) {
    constexpr int kCell = 6;
    c.fill_rect(r.x1, r.y1, r.x2, r.y2, th.text);
    for (int y = r.y1; y < r.y2; y += kCell) {
        for (int x = r.x1 + ((y - r.y1) / kCell % 2) * kCell; x < r.x2; x += 2 * kCell)
            c.fill_rect(x, y, std::min(x + kCell, r.x2), std::min(y + kCell, r.y2), th.background);
    }
    c.fill_rect(r.x1, r.y1, r.x2, r.y2, color);
    c.stroke_round_rect(r, 2, 2, {.color = th.panel_border});
}

// Каналы цвета в редакторе темы — по порядку core::ThemeEditor::channel.
constexpr std::array<std::string_view, core::kColorChannels> kChannels{"Красный", "Зелёный",
                                                                       "Синий", "Непрозрачность"};

// Кнопки «−» и «+» ряда со ступенями.
// Тексты туториала: по одному на шаг.
constexpr auto kTutorial = std::to_array<std::string_view>({
    "Добро пожаловать в DP AIM Trainer! Щёлкни по сценарию — выбрать, ещё щелчок или плашка "
    "— замер через 3 секунды. «✎» — изменить сценарий, «Новый сценарий» — свой.",
    "«Реакция на цвет»: щёлкни, как только окно сменит цвет. Раньше — фальстарт.",
    "С целями: чем ближе к центру — тем выше точность. Бомбы (белый крест) лучше не трогать!",
    "Esc — закончить замер, R — заново, M — в меню. «★» — страница сценария с рекордом. Удачи!",
});
static_assert(kTutorial.size() == core::kTutorialSteps);

}  // namespace

void steppers(Canvas& c, const core::Theme& th, const Rect& minus, const Rect& plus) {
    for (const Rect& r : {minus, plus})
        c.fill_round_rect(r, 6, 6, th.button);
    c.text_centered(minus, "-", kText, th.button_text);
    c.text_centered(plus, "+", kText, th.button_text);
}

std::string_view preset_name(int i) {
    return core::tr(core::kPresets.at(static_cast<std::size_t>(i)).name);
}

int difficulty_mark(Canvas& c, const core::Theme& th, int x, int cy, core::Difficulty d,
                    int alpha) {
    if (d == core::Difficulty::None) return x;
    const core::Rgba color = d == core::Difficulty::Easy     ? th.good
                             : d == core::Difficulty::Medium ? th.gold
                             : d == core::Difficulty::Hard   ? th.warn
                                                             : th.enemy;
    // Кружок — с тёмным краем: виден и на цветной строке списка.
    constexpr int kStep = 9;
    const int count = static_cast<int>(d);
    for (int i = 0; i < count; ++i) {
        const int cx = x + 4 + i * kStep;
        c.fill_circle(cx, cy, 4, with_alpha(th.background, alpha));
        c.fill_circle(cx, cy, 3, with_alpha(color, alpha));
    }
    return x + count * kStep;
}

std::string fit_text(Canvas& c, std::string_view s, int width, Font font) {
    return core::fit_right(s, width,
                           [&](std::string_view line) { return c.text_width(line, font); });
}

void list_bar(Canvas& c, const core::Theme& th, const Rect& track, int first, int visible,
              int total) {
    if (total <= visible) return;
    c.fill_round_rect(track, 3, 3, th.row);
    const int track_h = track.y2 - track.y1;
    const int thumb_h = std::max(16, round_int(static_cast<double>(track_h) * visible / total));
    const int thumb_y =
        track.y1 + round_int(static_cast<double>(track_h - thumb_h) * first / (total - visible));
    c.fill_round_rect(track.x1, thumb_y, track.x2, thumb_y + thumb_h, 3, 3, th.accent);
}

void render_help(Canvas& c, const core::Theme& th, int scroll) {
    const Rect p = core::help_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 14, "Справка");
    const int top = p.y1 + core::kHelpTop;
    for (int i = 0; i < core::kHelpVisibleLines; ++i) {
        const int at = scroll + i;
        if (at >= static_cast<int>(core::kHelp.size())) break;
        const core::HelpLine& line = core::kHelp.at(static_cast<std::size_t>(at));
        const int y = top + i * core::kHelpLineH;
        // Версия сборки — для отчёта об ошибке (D-49).
        const std::string_view version = kVersionFromGit ? kVersion : core::tr("без Git");
        const std::string text = std::string(core::tr(line.text)) +
                                 (line.version ? std::string(version) : std::string());
        c.text_centered(p.x1 + 20, y, p.x2 - 30, y + core::kHelpLineH, text,
                        line.heading ? kTextBold : kText, line.heading ? th.accent : th.text);
    }
    // Полоса прокрутки: дорожка и бегунок — доля и место видимых строк.
    const Rect track = core::help_track();
    c.fill_round_rect(track, 6, 6, th.row);
    const int track_h = track.y2 - track.y1;
    const auto total = static_cast<double>(core::kHelp.size());
    const int thumb_h = std::max(20, round_int(track_h * core::kHelpVisibleLines / total));
    const int thumb_y =
        track.y1 + (core::kHelpMaxScroll > 0 ? round_int(static_cast<double>(track_h - thumb_h) *
                                                         scroll / core::kHelpMaxScroll)
                                             : 0);
    c.fill_round_rect(track.x1, thumb_y, track.x2, thumb_y + thumb_h, 6, 6, th.accent);
    c.text_centered(p.x1, p.y2 - 26, p.x2, p.y2 - 6,
                    core::tr("↑ ↓ и колёсико — листать · Esc или клик вне панели — закрыть"), kText,
                    th.text_dim);
}

std::string fit_path(Canvas& c, std::string_view prefix, std::string_view path, int width) {
    return core::fit_left(prefix, path, width,
                          [&](std::string_view line) { return c.text_width(line, kText); });
}

void render_settings(Canvas& c, const core::Theme& th, const core::Profile& profile,
                     std::string_view folder, const std::optional<core::HardwareSet>& hardware) {
    const core::Settings& s = profile.settings;
    const Rect p = core::settings_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 12, "Настройки");

    // Один размер шрифта во всех рядах (D-43); widest — строка с самым
    // длинным значением: число меняется, а подпись стоит (D-43).
    const auto stepper = [&](int row, const std::string& text, const std::string& widest) {
        const int y = core::settings_row_y(row);
        c.pair_centered(p.x1 + 20, y, p.x2 - 120, y + core::kSettingsButton, text, kText, th.label,
                        th.text, widest);
        steppers(c, th, core::settings_minus(row), core::settings_plus(row));
    };
    const auto toggle = [&](int row, const std::string& text) {
        const Rect r = core::settings_toggle(row);
        c.fill_round_rect(r, 8, 8, th.row);
        c.pair_centered(r, text, kText, th.label, th.text);
    };
    const auto on_off = [](bool on) { return on ? "ON" : "OFF"; };
    stepper(core::kSettingsAverageRow, core::trf("Среднее за N замеров: {}", s.average_runs),
            core::trf("Среднее за N замеров: {}", core::kMaxAverageRuns));
    stepper(core::kSettingsSensitivityRow, core::trf("Чувствительность 3D: {:.2f}", s.sensitivity),
            core::trf("Чувствительность 3D: {:.2f}", core::kMaxSensitivity));
    toggle(core::kSettingsSoundRow, core::trf("Звук: {}", on_off(s.sound)));
    // «Тема» — по кругу, «Изменить» — редактор (D-51); длинное имя темы
    // игрока — с «…».
    const Rect cycle = core::settings_theme_cycle();
    c.fill_round_rect(cycle, 8, 8, th.row);
    const std::string_view theme_label = core::tr("Тема: ");
    c.pair_centered(cycle,
                    std::string(theme_label) +
                        fit_text(c, core::theme_title(s.theme),
                                 cycle.x2 - cycle.x1 - 16 - c.text_width(theme_label, kText)),
                    kText, th.label, th.text);
    const Rect edit = core::settings_theme_edit();
    c.fill_round_rect(edit, 8, 8, th.control);
    c.text_centered(edit, core::tr("Изменить"), kText, th.text);
    toggle(core::kSettingsFontRow,
           core::trf("Шрифт: {}", s.font == 1 ? "DejaVu Sans Mono" : "DejaVu Sans Condensed"));
    // Название языка — на нём самом (D-54).
    toggle(core::kSettingsLanguageRow, core::trf("Язык: {}", core::lang_name(core::lang())));
    toggle(core::kSettingsMenuEffectsRow, core::trf("Эффекты меню: {}", on_off(s.menu_effects)));
    toggle(core::kSettingsTexturesRow,
           core::trf("Текстуры 3D: {}", core::tr(core::texture_set_name(s.textures))));
    toggle(core::kSettingsHudRow, core::trf("Интерфейс замера: {}", on_off(s.hud)));
    toggle(core::kSettingsReplaysRow, core::trf("Запись реплеев: {}", on_off(s.replays)));
    toggle(core::kSettingsOpenFolderRow, std::string(core::tr("Открыть папку сохранений")));
    const Rect folder_row = core::settings_toggle(core::kSettingsChooseFolderRow);
    toggle(core::kSettingsChooseFolderRow,
           fit_path(c, core::tr("Папка: "), folder, folder_row.x2 - folder_row.x1 - 16));
    // Каталог упражнений (D-105) — предустановленные: закрепить или
    // копию к себе (D-109); справа — «Импорт» сценария из файла (D-97).
    const Rect builtins = core::settings_builtins();
    c.fill_round_rect(builtins, 8, 8, th.row);
    c.text_centered(builtins, core::tr("Каталог упражнений"), kText, th.text);
    const Rect import = core::settings_import();
    c.fill_round_rect(import, 8, 8, th.control);
    c.text_centered(import, core::tr("Импорт…"), kText, th.text);
    // «Оборудование» — набор по кругу, «Калибровка» — новый набор (D-89).
    const Rect hw = core::settings_hardware_cycle();
    c.fill_round_rect(hw, 8, 8, th.row);
    const std::string_view hw_label = core::tr("Оборудование: ");
    c.pair_centered(
        hw,
        std::string(hw_label) + fit_text(c, hardware ? hardware->name : core::tr("без поправки"),
                                         hw.x2 - hw.x1 - 16 - c.text_width(hw_label, kText)),
        kText, th.label, th.text);
    const Rect calibrate = core::settings_hardware_calibrate();
    c.fill_round_rect(calibrate, 8, 8, th.control);
    c.text_centered(calibrate, core::tr("Калибровка"), kText, th.text);

    const Rect reset = core::settings_reset();
    c.fill_round_rect(reset, 8, 8, th.control);
    c.text_centered(reset, core::tr("Сбросить"), kText, th.text);
    panel_footer(c, th, p, "Клик вне панели — закрыть");
}

namespace {

// Подсказки калибровки (D-89): какое число брать из обзоров, чтобы не
// вычесть то, что программа вычитает сама (D-75), — при сомнении меньше.
constexpr std::array<std::string_view, core::kCalibrationHintLines> kMonitorHint{
    "Число — из обзора монитора с замером задержки (TFTCentral,",
    "Monitors Unboxed, RTINGS) на твоей частоте: обработка сигнала",
    "плюс половина отклика G2G. Дана только общая задержка (input",
    "lag) — вычти полпериода обновления: при 144 Гц — 3,5 мс.",
    "Развёртку программа вычтет сама; сомневаешься — бери меньше.",
};
constexpr std::array<std::string_view, core::kCalibrationHintLines> kMouseHint{
    "Число — из обзора мыши с замером: задержка щелчка (click",
    "latency). Опрос USB программа вычитает сама — вычти из числа",
    "полпериода опроса: 1000 Гц — 0,5 мс, 4000 Гц — 0,13 мс.",
    "Не знаешь числа — оставь 0: поправка не больше известного.",
    "Набор — монитор и мышь вместе; выбор — в настройках.",
};
// Съёмка телефоном (D-89, способ 2): как снимать и что считать.
constexpr std::array<std::string_view, core::kShootHintLines> kShootHint{
    "Телефон — на замедленную съёмку 240 к/с; в кадре — палец на",
    "кнопке мыши и экран. Свет — дневной или лампа без мерцания.",
    "«Экран съёмки»: нажимай кнопку — на каждое нажатие вспышка с",
    "номером. На видео считай кадры: от первого, где кнопка нажата",
    "до упора, до первого кадра со вспышкой. Введи кадры у вспышек",
    "по номерам — хотя бы трёх; программа вычтет то, что видит сама.",
};

// Вторая мышь на экране (D-89, способ 3; Casiez и др., 2015): какая мышь,
// куда положить, что программа мерит.
constexpr std::array<std::string_view, core::kSensorHintLines> kSensorHint{
    "Вторая оптическая мышь со светодиодом (не лазерная) ложится",
    "датчиком на экран; программа сдвигает под ней полосы, а мышь",
    "замечает сдвиг и шлёт движение. От показа кадра до движения —",
    "задержка экрана; программа вычтет вывод кадра и опрос мыши.",
    "Экран — на полную яркость, окно — как при замерах; мышь —",
    "на ровном месте, не трогать. Нужен Windows: свой сырой ввод.",
};
constexpr std::array<std::string_view, core::kSensorMouseHintLines> kSensorMouseHint{
    "Кнопку мыши этот способ не меряет: число — из обзора, как",
    "на вкладке «Ввод чисел»; не знаешь — оставь 0.",
};

// Вкладка второй мыши: инструкция, «Экран замера», итог, мышь из обзоров.
void render_sensor_tab(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect p = core::calibration_panel();
    for (int k = 0; k < core::kSensorHintLines; ++k) {
        const int y = core::shoot_hint_y() + k * core::kCalibrationHintH;
        c.text_centered(p.x1 + 16, y, p.x2 - 16, y + core::kCalibrationHintH,
                        core::tr(kSensorHint.at(static_cast<std::size_t>(k))), kText, th.text_dim);
    }
    // Без своего потока сырого ввода мыши не различить — кнопка бледная.
    const bool can = menu.sensor_available();
    const Rect start = core::calibration_shoot_button();
    c.fill_round_rect(start, 8, 8, can ? th.button : th.control);
    c.text_centered(start, core::tr("Экран замера"), kTextBold, can ? th.button_text : th.text_dim);
    std::string result;
    core::Rgba color = th.text_dim;
    if (!can) {
        result = core::tr("Нет своего сырого ввода мыши: замер — только на Windows");
    } else if (menu.sensor_flips() == 0) {
        result = core::tr("Сначала — «Экран замера»");
    } else if (const std::optional<double> corr = menu.sensor_correction()) {
        result = core::trf("Монитор: {:.1f} мс · замечено {} из {}", *corr, menu.sensor_seen(),
                           menu.sensor_flips());
        color = th.text;
    } else {
        result = core::trf("Замечено {} из {} — мало: проверь мышь и яркость", menu.sensor_seen(),
                           menu.sensor_flips());
    }
    const int y = core::sensor_result_y();
    c.text_centered(p.x1 + 16, y, p.x2 - 16, y + 20, result, kText, color);
    const Rect r = core::sensor_mouse_row();
    c.fill_round_rect(r, 8, 8, th.row);
    c.pair_centered(r.x1 + 12, r.y1, core::sensor_mouse_minus().x1 - 12, r.y2,
                    core::trf("Мышь: {:.1f} мс", menu.calibration().mouse_ms), kText, th.label,
                    th.text, core::trf("Мышь: {:.1f} мс", core::kMaxMouseMs));
    steppers(c, th, core::sensor_mouse_minus(), core::sensor_mouse_plus());
    for (int k = 0; k < core::kSensorMouseHintLines; ++k) {
        const int hy = r.y2 + 6 + k * core::kCalibrationHintH;
        c.text_centered(r.x1, hy, r.x2, hy + core::kCalibrationHintH,
                        core::tr(kSensorMouseHint.at(static_cast<std::size_t>(k))), kText,
                        th.text_dim);
    }
}

// Вкладка съёмки: инструкция, «Экран съёмки», кадры у вспышек и итог.
void render_shoot_tab(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect p = core::calibration_panel();
    for (int k = 0; k < core::kShootHintLines; ++k) {
        const int y = core::shoot_hint_y() + k * core::kCalibrationHintH;
        c.text_centered(p.x1 + 16, y, p.x2 - 16, y + core::kCalibrationHintH,
                        core::tr(kShootHint.at(static_cast<std::size_t>(k))), kText, th.text_dim);
    }
    const Rect shoot = core::calibration_shoot_button();
    c.fill_round_rect(shoot, 8, 8, th.button);
    c.text_centered(shoot, core::tr("Экран съёмки"), kTextBold, th.button_text);
    const std::vector<std::optional<double>>& visible = menu.shot_visible();
    const std::vector<int>& frames = menu.shot_frames();
    const int shots = std::min(static_cast<int>(visible.size()), core::kMaxShots);
    for (int i = 0; i < shots; ++i) {
        const Rect r = core::calibration_shot(i);
        c.fill_round_rect(r, 6, 6, th.row);
        const int f = frames.at(static_cast<std::size_t>(i));
        const std::string text = !visible.at(static_cast<std::size_t>(i))
                                     ? core::trf("Вспышка {}: не показана", i + 1)
                                 : f > 0 ? core::trf("Вспышка {}: кадров {}", i + 1, f)
                                         : core::trf("Вспышка {}: кадров —", i + 1);
        c.text_centered(r.x1 + 4, r.y1, core::calibration_shot_minus(i).x1 - 4, r.y2, text, kText,
                        f > 0 ? th.text : th.text_dim);
        steppers(c, th, core::calibration_shot_minus(i), core::calibration_shot_plus(i));
    }
    // Итог: поправка по снимкам, совет переснять при разбросе.
    const int y = core::calibration_result_y();
    std::string result;
    core::Rgba color = th.text_dim;
    if (shots == 0) {
        result = core::tr("Сначала — «Экран съёмки», затем кадры с видео");
    } else if (const std::optional<double> corr = menu.shot_correction()) {
        result = core::trf("Поправка: {:.1f} мс", *corr);
        color = th.text;
        if (core::frames_spread(frames) > core::kMaxSpreadFrames)
            result += core::tr(" · разброс больше 2 кадров — лучше переснять");
    } else {
        result = core::trf("Нужны кадры хотя бы {} вспышек", core::kMinShots);
    }
    c.text_centered(p.x1 + 16, y, p.x2 - 16, y + 20, result, kText, color);
}

}  // namespace

void render_calibration(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect p = core::calibration_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 8, "Калибровка оборудования");
    const core::HardwareSet& set = menu.calibration();
    // Вкладки способа (D-89): выбранная — ярче.
    for (const auto& [i, name] : {std::pair{0, "Ввод чисел"}, std::pair{1, "Съёмка телефоном"},
                                  std::pair{2, "Вторая мышь"}}) {
        const Rect tab = core::calibration_tab(i);
        const bool on = i == static_cast<int>(set.method);
        c.fill_round_rect(tab, 8, 8, on ? th.button : th.control);
        c.text_centered(tab, core::tr(name), kText, on ? th.button_text : th.text_dim);
    }
    // Имя набора — поле: набирается сразу, курсор — за последним знаком.
    const Rect field = core::calibration_name();
    c.fill_round_rect(field, 8, 8, th.row);
    c.stroke_round_rect(field, 8, 8, {.color = th.accent});
    const std::string_view label = core::tr("Набор: ");
    const int ty = field.y1 + (field.y2 - field.y1 - c.line_height(kText)) / 2;
    c.text(field.x1 + 12, ty, label, kText, th.label);
    const int name_x = field.x1 + 12 + c.text_width(label, kText);
    c.text(name_x, ty, set.name, kTextBold, th.text);
    const int caret = name_x + c.text_width(set.name, kTextBold) + 1;
    c.fill_rect(caret, field.y1 + 6, caret + 2, field.y2 - 6, th.accent);
    if (set.name.empty())
        c.text(caret + 8, ty, core::tr("например: монитор + мышь"), kText, th.text_dim);

    const auto row = [&](int i, const std::string& text, const std::string& widest,
                         const std::array<std::string_view, core::kCalibrationHintLines>& hint) {
        const Rect r = core::calibration_row(i);
        c.fill_round_rect(r, 8, 8, th.row);
        c.pair_centered(r.x1 + 12, r.y1, core::calibration_minus(i).x1 - 12, r.y2, text, kText,
                        th.label, th.text, widest);
        steppers(c, th, core::calibration_minus(i), core::calibration_plus(i));
        const int y = core::calibration_hint_y(i);
        for (int k = 0; k < core::kCalibrationHintLines; ++k)
            c.text_centered(r.x1, y + k * core::kCalibrationHintH, r.x2,
                            y + (k + 1) * core::kCalibrationHintH,
                            core::tr(hint.at(static_cast<std::size_t>(k))), kText, th.text_dim);
    };
    if (set.method == core::HardwareMethod::Camera) {
        render_shoot_tab(c, th, menu);
    } else if (set.method == core::HardwareMethod::Sensor) {
        render_sensor_tab(c, th, menu);
    } else {
        row(core::kCalibrationMonitor, core::trf("Монитор: {:.1f} мс", set.monitor_ms),
            core::trf("Монитор: {:.1f} мс", core::kMaxMonitorMs), kMonitorHint);
        row(core::kCalibrationMouse, core::trf("Мышь: {:.1f} мс", set.mouse_ms),
            core::trf("Мышь: {:.1f} мс", core::kMaxMouseMs), kMouseHint);
    }

    const Rect save = core::calibration_button(core::CalibrationButton::Save);
    c.fill_round_rect(save, 8, 8, menu.can_save_hardware() ? th.button : th.control);
    c.text_centered(save, core::tr("Сохранить набор"), kTextBold,
                    menu.can_save_hardware() ? th.button_text : th.text_dim);
    const Rect cancel = core::calibration_button(core::CalibrationButton::Cancel);
    c.fill_round_rect(cancel, 8, 8, th.control);
    c.text_centered(cancel, core::tr("Отмена"), kTextBold, th.text);
    panel_footer(c, th, p, "Enter — сохранить · Esc — назад");
}

void render_theme_editor(Canvas& c, const core::Theme& th, const core::ThemeEditor& e) {
    const Rect p = core::theme_editor_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 4, "Редактор темы");
    const std::string where = e.new_file() && core::builtin_theme(e.base()) != nullptr
                                  ? core::trf("«{}» — встроенная: запишется темой «{}»",
                                              core::theme_title(e.base()), e.name())
                                  : core::trf("Тема «{}» — файл themes/{}.ini", e.name(), e.name());
    c.text_centered(p.x1 + 16, p.y1 + 34, p.x2 - 16, p.y1 + 54,
                    fit_text(c, where, p.x2 - p.x1 - 40), kText, th.text_dim);

    // Список ролей: образец и что красит.
    for (int i = 0; i < core::kEditorRows; ++i) {
        const int role = e.scroll() + i;
        const core::ThemeKey& k = core::kThemeKeys.at(static_cast<std::size_t>(role));
        const Rect r = core::theme_editor_row(i);
        if (role == e.selected()) {
            c.fill_round_rect(r, 6, 6, th.row);
            c.stroke_round_rect(r, 6, 6, {.color = th.accent});
        }
        color_sample(c, th, {r.x1 + 4, r.y1 + 3, r.x1 + 22, r.y1 + 21},
                     core::theme_color(e.theme(), k));
        const int x = r.x1 + 30;
        c.text_left(x, r.y1 + 1, r.x2 - 4, r.y2, fit_text(c, core::tr(k.meaning), r.x2 - 4 - x),
                    kText, th.text);
    }
    const Rect track = core::theme_editor_track();
    c.fill_round_rect(track, 4, 4, th.row);
    const int track_h = track.y2 - track.y1;
    const int thumb_h =
        round_int(static_cast<double>(track_h) * core::kEditorRows / core::kThemeRoles);
    const int thumb_y = track.y1 + round_int(static_cast<double>(track_h - thumb_h) * e.scroll() /
                                             core::kEditorMaxScroll);
    c.fill_round_rect(track.x1, thumb_y, track.x2, thumb_y + thumb_h, 4, 4, th.accent);

    // Выбранная роль: ключ файла, что красит, образец, цвет и каналы.
    const core::ThemeKey& k = e.key();
    const Rect sample = core::theme_editor_sample();
    const int rx1 = sample.x1;
    const int rx2 = p.x2 - 16;
    c.text_left(rx1, p.y1 + 56, rx2, p.y1 + 78, k.key, kTextBold, th.accent);
    c.text_left(rx1, p.y1 + 80, rx2, p.y1 + 126, core::tr(k.meaning), kText, th.text);
    color_sample(c, th, sample, e.color());
    const core::Rgba col = e.color();
    c.text_left(sample.x2 + 16, sample.y1 + 30, rx2, sample.y2,
                std::format("#{:02X}{:02X}{:02X}{:02X}", col.r, col.g, col.b, col.a), kText,
                th.text);
    for (int ch = 0; ch < core::kColorChannels; ++ch) {
        // Подпись — от левого края ползунка: рамка — по ширине строки.
        const Rect label = core::theme_editor_label(ch);
        const std::string text = std::format(
            "{}: {}", core::tr(kChannels.at(static_cast<std::size_t>(ch))), e.channel(ch));
        c.pair_centered(label.x1, label.y1, label.x1 + c.text_width(text, kText), label.y2, text,
                        kText, th.label, th.text);
        const Rect s = core::theme_editor_slider(ch);
        const int mid = (s.y1 + s.y2) / 2;
        c.fill_round_rect(s.x1, mid - 4, s.x2, mid + 4, 4, 4, th.row);
        const int x = s.x1 + round_int(static_cast<double>(s.x2 - s.x1) * e.channel(ch) / 255);
        if (x > s.x1 + 4) c.fill_round_rect(s.x1, mid - 4, x, mid + 4, 4, 4, th.accent);
        c.fill_circle(x, mid, 8, th.text);
    }
    const Rect reset = core::theme_editor_reset();
    c.fill_round_rect(reset, 8, 8, th.control);
    c.text_centered(reset, core::tr("Как в основе"), kText, th.text);

    c.text_centered(p.x1 + 16, p.y1 + 476, p.x2 - 16, p.y1 + 500,
                    core::tr("↑ ↓ — роль · колёсико над ползунком — ±1 · Esc — закрыть без записи"),
                    kText, th.text_dim);
    const Rect save = core::theme_editor_save();
    c.fill_round_rect(save, 8, 8, e.changed() || e.new_file() ? th.good : faded(th.good, 0.4));
    c.text_centered(save, core::tr("Сохранить"), kText, th.text);
    const Rect cancel = core::theme_editor_cancel();
    c.fill_round_rect(cancel, 8, 8, th.control);
    c.text_centered(cancel, core::tr("Отмена"), kText, th.text);
}

namespace {

/// Строка «Заготовки: …» (D-92): отмеченные через «+»; не влезают — первая
/// и сколько ещё; справа — стрелка списка.
void render_presets_line(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect line = core::constructor_presets();
    c.fill_round_rect(line, 8, 8, menu.presets_open() ? th.control : th.row);
    const std::string_view label = core::tr("Заготовки: ");
    const int ty = line.y1 + (line.y2 - line.y1 - c.line_height(kText)) / 2;
    c.text(line.x1 + 12, ty, label, kText, th.label);
    const int x = line.x1 + 12 + c.text_width(label, kText);
    const int room = line.x2 - 36 - x;
    const std::vector<int>& marks = menu.preset_marks();
    std::string text;
    for (const int i : marks)
        text += (text.empty() ? "" : " + ") + std::string(preset_name(i));
    if (marks.empty()) {
        c.text(x, ty, "—", kText, th.text_dim);
    } else {
        if (c.text_width(text, kTextBold) > room)
            text = core::trf("{} + ещё {}", preset_name(marks.front()), marks.size() - 1);
        c.text(x, ty, text, kTextBold, th.text);
    }
    // Стрелка: вниз — список закрыт, вверх — открыт.
    const int ax = line.x2 - 20;
    const int ay = (line.y1 + line.y2) / 2;
    const int dy = menu.presets_open() ? -4 : 4;
    const std::array<IntPoint, 3> arrow{{{ax - 6, ay - dy}, {ax + 6, ay - dy}, {ax, ay + dy}}};
    c.fill_polygon(arrow, th.text);
}

/// Список заготовок с отметками (D-92): цвет вида, как у строк меню;
/// заготовка, которая не подходит к отмеченным, — бледная.
void render_presets_list(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect list = core::constructor_presets_list();
    // Непрозрачный: строки опций под ним не просвечивают.
    c.fill_round_rect(list, 8, 8, th.background);
    c.fill_round_rect(list, 8, 8, th.panel);
    c.stroke_round_rect(list, 8, 8, {.color = th.accent});
    const std::vector<int>& marks = menu.preset_marks();
    for (int i = 0; i < core::kPresetCount; ++i) {
        const Rect r = core::constructor_preset_item(i);
        const bool marked = std::ranges::find(marks, i) != marks.end();
        const double share = marked || core::preset_fits(marks, i) ? 1.0 : 0.35;
        if (marked) c.fill_round_rect(r, 6, 6, th.row);
        const int cy = (r.y1 + r.y2) / 2;
        const Rect box{r.x1 + 8, cy - 7, r.x1 + 22, cy + 7};
        if (marked) {
            c.fill_round_rect(box, 3, 3, th.accent);
            const Pen tick{.color = th.text, .width = 2};
            c.line(box.x1 + 3, cy, box.x1 + 6, cy + 4, tick);
            c.line(box.x1 + 6, cy + 4, box.x2 - 3, cy - 4, tick);
        } else {
            c.stroke_round_rect(box, 3, 3, {.color = faded(th.text_dim, share)});
        }
        c.fill_circle(r.x1 + 34, cy, 4, faded(th.presets.at(static_cast<std::size_t>(i)), share));
        const int ty = r.y1 + (r.y2 - r.y1 - c.line_height(kText)) / 2;
        c.text(r.x1 + 46, ty, preset_name(i), marked ? kTextBold : kText, faded(th.text, share));
    }
}

}  // namespace

// Строки — только те, что относятся к замеру (shown_rows).
namespace {

/// Вкладки редактора этапов (D-97): вид «Опции | Переход | Нейросеть | О
/// сценарии», этапы и варианты с «+»; правимые — ярче, этап с условием — с
/// меткой «✓».
void render_stage_tabs(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    constexpr std::array<std::string_view, core::kEditorViews> kViews{"Опции", "Переход",
                                                                      "Нейросеть", "О сценарии"};
    for (int tab = 0; tab < core::kEditorViews; ++tab) {
        const Rect r = core::editor_view_tab(tab);
        const bool on = static_cast<int>(menu.editor_view()) == tab;
        c.fill_round_rect(r, 8, 8, on ? th.control : th.row);
        c.text_centered(r, core::tr(kViews.at(static_cast<std::size_t>(tab))), kText,
                        on ? th.text : th.text_dim);
    }
    const std::vector<core::Stage>& stages = menu.editor_stages();
    const auto label = [&](const Rect& r, std::string_view text) {
        c.text(r.x1, r.y1 + (r.y2 - r.y1 - c.line_height(kText)) / 2, core::tr(text), kText,
               th.label);
    };
    const auto tab = [&](const Rect& r, const std::string& text, bool on, bool marked) {
        c.fill_round_rect(r, 6, 6, on ? th.accent : th.row);
        c.text_centered(r, text, kTextBold, on ? th.background : th.text);
        if (marked) c.fill_rect(r.x1 + 6, r.y2 - 4, r.x2 - 6, r.y2 - 2, th.good);
    };
    label(core::editor_stage_label(), "Этап:");
    const auto count = static_cast<int>(stages.size());
    for (int i = 0; i < count; ++i)
        tab(core::editor_stage_tab(i), std::to_string(i + 1), i == menu.draft_stage(),
            core::has_condition(stages.at(static_cast<std::size_t>(i))));
    if (count < core::kMaxStages) tab(core::editor_stage_tab(count), "+", false, false);
    label(core::editor_variant_label(), "Вариант:");
    const auto variants =
        static_cast<int>(stages.at(static_cast<std::size_t>(menu.draft_stage())).variants.size());
    for (int i = 0; i < variants; ++i)
        tab(core::editor_variant_tab(i), std::to_string(i + 1), i == menu.draft_variant(), false);
    if (variants < core::kMaxVariants) tab(core::editor_variant_tab(variants), "+", false, false);
}

/// Вид «Переход» (D-97): условие перехода этапа, попытки, сдвиг этапа,
/// удаление этапа и варианта.
void render_transition(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const core::Stage& stage =
        menu.editor_stages().at(static_cast<std::size_t>(menu.draft_stage()));
    const bool accuracy = std::ranges::any_of(stage.variants, core::accuracy_applies);
    const bool reaction = std::ranges::any_of(stage.variants, core::reaction_applies);
    const bool hold = std::ranges::any_of(stage.variants, core::hold_applies);
    const bool condition = core::has_condition(stage);
    const auto stages = static_cast<int>(menu.editor_stages().size());
    // «Усложнять» (D-100): значения краёв — словами конструктора у
    // выбранного варианта.
    const core::MeasureOptions& shown =
        stage.variants.at(static_cast<std::size_t>(menu.draft_variant()));
    const core::Adaptation& adapt = stage.adapt;
    for (int r = 0; r < core::kStageRows; ++r) {
        const auto row = static_cast<core::StageRow>(r);
        const Rect box = core::constructor_row(r);
        const int row_y = box.y1 + (box.y2 - box.y1 - c.line_height(kText)) / 2;
        std::string text(core::stage_label(row));
        std::string value = core::stage_value(stage, shown, row);
        bool active = true;
        bool steps = true;
        switch (row) {
            case core::StageRow::Accuracy: active = accuracy; break;
            case core::StageRow::Reaction: active = reaction; break;
            case core::StageRow::Hold: active = hold; break;
            case core::StageRow::Attempts: active = condition; break;
            case core::StageRow::Adapt: steps = false; break;
            case core::StageRow::AdaptEasy:
            case core::StageRow::AdaptHard:
            case core::StageRow::AdaptSteps: active = adapt.active(); break;
            case core::StageRow::Move:
                text = core::trf("Этап {} из {}: сдвинуть", menu.draft_stage() + 1, stages);
                value = "◀ ▶";
                active = stages > 1;
                break;
            case core::StageRow::DeleteStage:
                text = core::trf("Удалить этап {}", menu.draft_stage() + 1);
                active = stages > 1;
                steps = false;
                break;
            case core::StageRow::DeleteVariant:
                text = core::trf("Удалить вариант {}", menu.draft_variant() + 1);
                active = stage.variants.size() > 1;
                steps = false;
                break;
        }
        c.fill_round_rect(box, 8, 8, th.row);
        c.text(box.x1 + 12, row_y, text, kText, active ? th.text : th.text_dim);
        // «Усложнять» — щелчком по строке: значение справа, как у поставщика.
        if (row == core::StageRow::Adapt)
            c.text(box.x2 - 12 - c.text_width(value, kText), row_y, value, kText,
                   adapt.active() ? th.accent : th.text_dim);
        if (!steps) continue;
        const Rect minus = core::constructor_minus(r);
        const Rect plus = core::constructor_plus(r);
        if (row == core::StageRow::Move) {
            for (const auto& [b, mark] : {std::pair{minus, "◀"}, std::pair{plus, "▶"}}) {
                c.fill_round_rect(b, 6, 6, active ? th.control : th.row);
                c.text_centered(b, mark, kText, active ? th.text : th.text_dim);
            }
            continue;
        }
        steppers(c, th, minus, plus);
        c.text_centered(minus.x2, box.y1, plus.x1, box.y2, value, kText,
                        active ? th.text : th.text_dim);
    }
    // Что делает переход — под строками.
    const Rect last = core::constructor_row(core::kStageRows - 1);
    c.text_centered(last.x1, last.y2 + 8, last.x2, last.y2 + 30,
                    core::tr(condition ? "Условие не выполнено — этап ещё раз, пока есть попытки"
                                       : "Без условия — следующий этап после любого итога"),
                    kText, th.text_dim);
    if (adapt.active())
        c.text_centered(last.x1, last.y2 + 30, last.x2, last.y2 + 52,
                        core::tr("Ступень: два успеха подряд — трудней, неудача — легче"), kText,
                        th.text_dim);
}

}  // namespace

/// Строки lines в прямоугольнике r шагом kAiLineH, с переносом: не
/// помещаются — последняя видимая кончается «…».
void ai_lines(Canvas& c, const Rect& r,
              const std::vector<std::pair<std::string, core::Rgba>>& lines) {
    const auto rows = static_cast<std::size_t>((r.y2 - r.y1) / core::kAiLineH);
    const int width = r.x2 - r.x1;
    std::vector<std::pair<std::string, core::Rgba>> wrapped;
    for (const auto& [text, color] : lines)
        for (std::string& line : c.wrap(text, kText, width))
            wrapped.emplace_back(std::move(line), color);
    if (wrapped.size() > rows && rows > 0) {
        wrapped.resize(rows);
        std::string& last = wrapped.back().first;
        last = core::fit_right(last + " …", width,
                               [&](std::string_view t) { return c.text_width(t, kText); });
    }
    int y = r.y1;
    for (const auto& [line, color] : wrapped) {
        c.text(r.x1, y, line, kText, color);
        y += core::kAiLineH;
    }
}

/// Поле ввода с подписью: текст или подсказка, курсор — когда в фокусе.
void ai_field(Canvas& c, const core::Theme& th, const Rect& r, std::string_view label,
              std::string_view value, std::string_view hint, bool focused) {
    c.fill_round_rect(r, 8, 8, th.row);
    if (focused) c.stroke_round_rect(r, 8, 8, {.color = th.accent});
    const int ty = r.y1 + (r.y2 - r.y1 - c.line_height(kText)) / 2;
    c.text(r.x1 + 12, ty, core::tr(label), kText, th.label);
    const int x = r.x1 + 12 + c.text_width(core::tr(label), kText) + 8;
    const int room = r.x2 - 12 - x;
    if (value.empty() && !focused) {
        c.text(
            x, ty,
            core::fit_right(hint, room, [&](std::string_view t) { return c.text_width(t, kText); }),
            kText, th.text_dim);
        return;
    }
    // Длинное значение — его конец: виден набираемый знак.
    const std::string shown = core::fit_left(
        {}, value, room - 4, [&](std::string_view t) { return c.text_width(t, kText); });
    c.text(x, ty, shown, kText, th.text);
    if (focused) {
        const int caret = x + c.text_width(shown, kText) + 1;
        c.fill_rect(caret, r.y1 + 6, caret + 2, r.y2 - 6, th.accent);
    }
}

void ai_button(Canvas& c, const core::Theme& th, const Rect& r, std::string_view text,
               core::Rgba color, bool active = true) {
    c.fill_round_rect(r, 8, 8, active ? color : faded(color, 0.4));
    c.text_centered(r, core::tr(text), kTextBold, active ? th.text : th.text_dim);
}

/// Вид «Нейросеть» (D-98): запрос, ответ и план — или настройки.
void render_ai_request(Canvas& c, const core::Theme& th, const core::AiPanel& ai,
                       const Rect& area) {
    const Rect box = core::ai_request_box(area);
    const bool focused = ai.field() == core::AiField::Request;
    c.fill_round_rect(box, 8, 8, th.row);
    if (focused) c.stroke_round_rect(box, 8, 8, {.color = th.accent});
    const Rect inner{box.x1 + 10, box.y1 + 4, box.x2 - 10, box.y2 - 2};
    if (ai.request().empty() && !focused) {
        ai_lines(c, inner,
                 {{std::string(core::tr("Что сделать со сценарием? Например: «добавь этап на цвет "
                                        "и сделай цели меньше»")),
                   th.text_dim}});
    } else {
        // Видно конец запроса: набираемое — на месте.
        std::vector<std::string> lines = c.wrap(ai.request(), kText, inner.x2 - inner.x1 - 4);
        const auto rows = static_cast<std::size_t>((inner.y2 - inner.y1) / core::kAiLineH);
        if (lines.size() > rows) lines.erase(lines.begin(), lines.end() - static_cast<long>(rows));
        int y = inner.y1;
        for (const std::string& line : lines) {
            c.text(inner.x1, y, line, kText, th.text);
            y += core::kAiLineH;
        }
        if (focused) {
            const std::string last = lines.empty() ? std::string{} : lines.back();
            const int cy = lines.empty() ? inner.y1 : y - core::kAiLineH;
            const int caret = inner.x1 + c.text_width(last, kText) + 1;
            c.fill_rect(caret, cy + 2, caret + 2, cy + core::kAiLineH - 2, th.accent);
        }
    }
    const bool waiting = ai.state() == core::AiState::Waiting;
    ai_button(c, th, core::ai_send(area), waiting ? "Прервать" : "Отправить",
              waiting ? th.warn : th.good);
    // Запись приложена (D-99) — кнопка обведена.
    const core::AiVideo& video = ai.video();
    ai_button(c, th, core::ai_video_open(area), "По видео…", th.control);
    if (video.attached) c.stroke_round_rect(core::ai_video_open(area), 8, 8, {.color = th.accent});
    ai_button(c, th, core::ai_settings_open(area), "Настройки нейросети", th.control);
    const core::AiSettings& s = ai.settings();

    std::vector<std::pair<std::string, core::Rgba>> lines;
    if (waiting)
        lines.emplace_back(ai.sent_video() && ai.calls() == 0
                               ? std::string(core::tr("Готовим кадры записи…"))
                               : core::trf("Нейросеть думает… обращений: {}", ai.calls()),
                           th.text_dim);
    else
        lines.emplace_back(core::trf("Запросов: {} из {}", s.usage.requests, s.requests_per_day),
                           th.text_dim);
    if (!ai.notice().empty()) lines.emplace_back(ai.notice(), th.accent);
    const core::AiOutcome& out = ai.outcome();
    if (ai.state() == core::AiState::Failed) lines.emplace_back(out.error, th.warn);
    if (ai.state() == core::AiState::Done) {
        if (!out.reply.empty()) lines.emplace_back(out.reply, th.text);
        if (!out.plan.empty()) {
            lines.emplace_back(std::string(core::tr("План правок:")), th.label);
            for (const std::string& p : out.plan)
                lines.emplace_back("• " + p, th.text);
        }
        if (!out.changed)
            lines.emplace_back(std::string(core::tr("Сценарий не изменился")), th.text_dim);
        for (const std::string& n : out.notes)
            lines.emplace_back(n, th.text_dim);
    }
    // Приложенная запись (D-99) видна и при уведомлении: она уйдёт с запросом.
    const bool idle = ai.state() == core::AiState::Idle;
    if (idle && video.attached) {
        const double end = video.clip.start_s + video.clip.length_s;
        std::string clip = core::trf("Запись: {} · {}–{} · кадров: {}", core::file_name(video.path),
                                     core::format_clip_time(video.clip.start_s),
                                     core::format_clip_time(end), core::clip_frames(video.clip));
        if (!video.game.empty()) clip += " · " + video.game;
        lines.emplace_back(std::move(clip), th.accent);
    }
    if (idle && ai.notice().empty()) {
        const std::string model = core::model_of(core::provider_settings(s));
        lines.emplace_back(
            core::trf("{} · {}", core::provider_title(s.provider),
                      model.empty() ? std::string(core::tr("модель не задана")) : model),
            th.text_dim);
        lines.emplace_back(
            std::string(video.attached
                            ? core::tr("Уходит поставщику: ваш запрос, этот сценарий, игра и кадры "
                                       "отрезка — видео целиком, звук и имя файла остаются здесь")
                            : core::tr("Уходит поставщику: ваш запрос и этот сценарий — больше "
                                       "ничего")),
            th.text_dim);
        lines.emplace_back(std::string(core::tr("Правки — планом: «Применить» меняет сценарий "
                                                "редактора, «Сохранить» — записывает")),
                           th.text_dim);
    }
    ai_lines(c, core::ai_reply_area(area), lines);
    if (ai.state() == core::AiState::Done || ai.state() == core::AiState::Failed) {
        ai_button(c, th, core::ai_apply(area), "Применить", th.good, ai.can_apply());
        ai_button(c, th, core::ai_discard(area), "Отбросить", th.control);
    }
    if (ai.versions() > 0) ai_button(c, th, core::ai_revert(area), "Вернуть прежний", th.control);
}

void render_ai_settings(Canvas& c, const core::Theme& th, const core::AiPanel& ai,
                        const Rect& area) {
    const core::AiSettings& s = ai.settings();
    const core::AiKeyState& key = ai.key_state();
    const auto row_y = [&](const Rect& r) {
        return r.y1 + (r.y2 - r.y1 - c.line_height(kText)) / 2;
    };
    const Rect provider = core::ai_setting_row(core::AiSettingRow::Provider, area);
    c.fill_round_rect(provider, 8, 8, th.row);
    c.text(provider.x1 + 12, row_y(provider), core::tr("Поставщик"), kText, th.text);
    const std::string title = core::provider_title(s.provider);
    c.text(provider.x2 - 12 - c.text_width(title, kText), row_y(provider), title, kText, th.accent);
    const std::string& model = s.models.at(static_cast<std::size_t>(s.provider));
    const std::string_view def = core::default_model(s.provider);
    ai_field(
        c, th, core::ai_setting_row(core::AiSettingRow::Model, area), "Модель:", model,
        def.empty() ? std::string(core::tr("впишите модель")) : core::trf("по умолчанию — {}", def),
        ai.field() == core::AiField::Model);
    const Rect url = core::ai_setting_row(core::AiSettingRow::Url, area);
    if (s.provider == core::Provider::Custom) {
        ai_field(c, th, url, "Адрес:", s.url, "http://localhost:11434/v1",
                 ai.field() == core::AiField::Url);
    } else {
        c.text(url.x1 + 12, row_y(url), core::tr("Адрес — у своего поставщика"), kText,
               th.text_dim);
    }
    const Rect key_row = core::ai_setting_row(core::AiSettingRow::Key, area);
    const bool typing = ai.field() == core::AiField::Key;
    const Rect key_field{key_row.x1, key_row.y1, core::ai_key_clear(area).x1 - 8, key_row.y2};
    const std::string dots(ai.key_input().size(), '*');
    ai_field(c, th, key_field, "Ключ API:", typing ? dots : std::string{},
             key.has_key ? core::trf("задан · …{}", key.tail)
                         : std::string(core::tr("не задан — вставьте Ctrl+V и Enter")),
             typing);
    ai_button(c, th, core::ai_key_clear(area), "Удалить", th.control, key.has_key);
    const Rect store = core::ai_setting_row(core::AiSettingRow::Store, area);
    c.text_left(store.x1 + 12, store.y1, store.x2, store.y2,
                key.persistent ? core::tr("Ключ — в системном хранилище, не в файлах программы")
                               : std::string_view(key.why),
                kText, key.persistent ? th.text_dim : th.warn);
    const Rect limit = core::ai_setting_row(core::AiSettingRow::Limit, area);
    c.fill_round_rect(limit, 8, 8, th.row);
    c.text(limit.x1 + 12, row_y(limit), core::tr("Запросов в день"), kText, th.text);
    steppers(c, th, core::ai_limit_minus(area), core::ai_limit_plus(area));
    c.text_centered(core::ai_limit_minus(area).x2, limit.y1, core::ai_limit_plus(area).x1, limit.y2,
                    std::to_string(s.requests_per_day), kText, th.text);
    const Rect usage = core::ai_setting_row(core::AiSettingRow::Usage, area);
    c.text(usage.x1 + 12, row_y(usage),
           core::trf("Сегодня: обращений {}, токенов {} · всего токенов {}", s.usage.requests,
                     s.usage.tokens_day, s.usage.tokens_total),
           kText, th.text_dim);
    const Rect check = core::ai_check(area);
    ai_button(c, th, check, ai.checking() ? "Проверяем…" : "Проверить подключение", th.control,
              !ai.checking());
    const Rect check_row = core::ai_setting_row(core::AiSettingRow::Check, area);
    const std::string check_text =
        core::fit_right(ai.check_text(), check_row.x2 - check.x2 - 20,
                        [&](std::string_view t) { return c.text_width(t, kText); });
    c.text(check.x2 + 12, row_y(check_row), check_text, kText, ai.check_ok() ? th.good : th.warn);
    // Путь к ffmpeg (D-99): пусто — ffmpeg из PATH.
    const Rect ffmpeg = core::ai_setting_row(core::AiSettingRow::Ffmpeg, area);
    ai_field(c, th, {ffmpeg.x1, ffmpeg.y1, core::ai_ffmpeg_check(area).x1 - 8, ffmpeg.y2},
             "ffmpeg:", s.ffmpeg, core::tr("из PATH — или впишите путь к ffmpeg"),
             ai.field() == core::AiField::Ffmpeg);
    ai_button(c, th, core::ai_ffmpeg_check(area), "Проверить", th.control, !ai.ffmpeg_checking());
    const Rect ffmpeg_state = core::ai_setting_row(core::AiSettingRow::FfmpegState, area);
    const std::string ffmpeg_text =
        ai.ffmpeg_checking() ? std::string(core::tr("Проверяем ffmpeg…"))
        : !ai.ffmpeg_text().empty()
            ? ai.ffmpeg_text()
            : std::string(core::tr("ffmpeg нужен для «По видео…»: ffmpeg.org"));
    c.text_left(ffmpeg_state.x1 + 12, ffmpeg_state.y1, ffmpeg_state.x2, ffmpeg_state.y2,
                ffmpeg_text, kText,
                ai.ffmpeg_text().empty() || ai.ffmpeg_checking() ? th.text_dim
                : ai.ffmpeg_ok()                                 ? th.good
                                                                 : th.warn);
    ai_button(c, th, core::ai_settings_close(area), "К запросу", th.control);
}

/// Секунды отрезка: целые — без дробной части.
std::string seconds_text(double s) {
    return std::abs(s - std::round(s)) < 0.05 ? core::trf("{} с", std::lround(s))
                                              : core::trf("{:.1f} с", s);
}

/// Ряд с подписью слева, значением между «−» и «+» и самими «−»/«+».
void stepper_row(Canvas& c, const core::Theme& th, const Rect& row, std::string_view label,
                 const std::string& value, const Rect& minus, const Rect& plus, bool active) {
    c.fill_round_rect(row, 8, 8, th.row);
    c.text_left(row.x1 + 12, row.y1, minus.x1 - 8, row.y2, core::tr(label), kText, th.text);
    if (active) steppers(c, th, minus, plus);
    c.text_centered(minus.x2, row.y1, plus.x1, row.y2, value, kText,
                    active ? th.text : th.text_dim);
}

/// «По видео…» (D-99): запись, кадр шкалы, отрезок, игра, шкала записи,
/// состояние и что уходит поставщику.
void render_ai_video(Canvas& c, const core::Theme& th, const core::AiPanel& ai, const Rect& area) {
    const core::AiVideo& v = ai.video();
    const bool ready = v.duration_s > 0.0;
    ai_field(c, th, core::ai_video_file(area), "Запись:", core::file_name(v.path),
             core::tr("не выбрана — «Выбрать…»"), false);
    ai_button(c, th, core::ai_video_pick(area), "Выбрать…", th.control);

    const Rect thumb = core::ai_video_thumb(area);
    c.fill_round_rect(thumb, 8, 8, th.row);
    if (!c.picture(thumb, v.thumb, v.thumb_id))
        c.text_centered(thumb,
                        v.reading ? core::tr("Читаем запись…") : core::tr("Кадр начала отрезка"),
                        kText, th.text_dim);

    stepper_row(c, th, core::ai_video_start(area), "Начало",
                ready ? core::format_clip_time(v.clip.start_s) : std::string("—"),
                core::ai_video_start_minus(area), core::ai_video_start_plus(area), ready);
    stepper_row(c, th, core::ai_video_length(area), "Длина отрезка",
                ready ? seconds_text(v.clip.length_s) : std::string("—"),
                core::ai_video_length_minus(area), core::ai_video_length_plus(area), ready);
    const Rect frames = core::ai_video_frames(area);
    const int count = core::clip_frames(v.clip);
    c.text_left(frames.x1 + 12, frames.y1, frames.x2, frames.y2,
                core::trf("Кадров: {} · через {:.2f} с", count, v.clip.length_s / count), kText,
                th.text_dim);
    ai_field(c, th, core::ai_video_game(area), "Игра:", v.game, core::tr("например, CS2"),
             ai.field() == core::AiField::Game);

    // Шкала записи: отрезок — цветом; щелчок — его начало.
    const Rect bar = core::ai_video_timeline(area);
    const int mid = (bar.y1 + bar.y2) / 2;
    c.fill_round_rect(bar.x1, mid - 4, bar.x2, mid + 4, 8, 8, th.row);
    if (ready) {
        const double w = bar.x2 - bar.x1;
        const int x1 = bar.x1 + static_cast<int>(std::lround(v.clip.start_s / v.duration_s * w));
        const int x2 =
            bar.x1 +
            static_cast<int>(std::lround((v.clip.start_s + v.clip.length_s) / v.duration_s * w));
        c.fill_round_rect(x1, mid - 7, std::max(x2, x1 + 4), mid + 7, 6, 6, th.accent);
    }

    std::vector<std::pair<std::string, core::Rgba>> lines;
    if (v.reading)
        lines.emplace_back(std::string(core::tr("Читаем запись…")), th.text_dim);
    else if (!v.problem.empty())
        lines.emplace_back(v.problem, th.warn);
    else if (ready)
        lines.emplace_back(
            core::trf("Запись: {} · отрезок {}–{}", core::format_clip_time(v.duration_s),
                      core::format_clip_time(v.clip.start_s),
                      core::format_clip_time(v.clip.start_s + v.clip.length_s)),
            th.text);
    if (ai.ffmpeg_checking())
        lines.emplace_back(std::string(core::tr("Проверяем ffmpeg…")), th.text_dim);
    else if (!ai.ffmpeg_ok() && !ai.ffmpeg_text().empty())
        lines.emplace_back(ai.ffmpeg_text(), th.warn);
    lines.emplace_back(
        std::string(core::tr("Уходят поставщику только кадры отрезка (JPEG, до 1280 точек), игра и "
                             "ваш запрос; видео целиком, звук, имя и путь файла остаются здесь")),
        th.text_dim);
    const Rect state = core::ai_video_state(area);
    ai_lines(c, {state.x1, state.y1, state.x2, core::ai_video_note(area).y2}, lines);

    ai_button(c, th, core::ai_apply(area), "Приложить", th.good, ready);
    if (v.attached) ai_button(c, th, core::ai_discard(area), "Убрать", th.control);
    ai_button(c, th, core::ai_settings_close(area), "К запросу", th.control);
}

void render_ai(Canvas& c, const core::Theme& th, const core::AiPanel& ai, const Rect& area) {
    if (ai.video_open())
        render_ai_video(c, th, ai, area);
    else if (ai.settings_open())
        render_ai_settings(c, th, ai, area);
    else
        render_ai_request(c, th, ai, area);
}

/// Вид «О сценарии» (D-102): описание с переносом, сложность щелчком,
/// метки и автор — поля набора, версия; набор — в поле с рамкой.
void render_about(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const core::ScenarioAbout& about = menu.draft_about();
    const core::AboutField focus = menu.about_field();
    // Описание: подпись и счёт знаков сверху, текст — строками ниже; не
    // влезает — при наборе последние строки (виден набираемый знак), иначе
    // первые.
    const Rect d = core::about_row(core::AboutRow::Description);
    const bool typing = focus == core::AboutField::Description;
    c.fill_round_rect(d, 8, 8, th.row);
    if (typing) c.stroke_round_rect(d, 8, 8, {.color = th.accent});
    c.text(d.x1 + 12, d.y1 + 4, core::tr("Описание:"), kText, th.label);
    const std::string count =
        std::format("{}/{}", core::utf8_length(about.description), core::kMaxDescription);
    c.text(d.x2 - 12 - c.text_width(count, kText), d.y1 + 4, count, kText, th.text_dim);
    const int width = d.x2 - d.x1 - 24;
    constexpr int kLines = 4;
    const int line_h = (d.y2 - d.y1 - 26) / kLines;
    if (about.description.empty() && !typing) {
        c.text(d.x1 + 12, d.y1 + 26, core::tr("Пусто — описание из опций и этапов"), kText,
               th.text_dim);
    } else {
        std::vector<std::string> lines = c.wrap(about.description, kText, width - 4);
        if (lines.empty()) lines.emplace_back();
        const auto first = typing ? std::max<std::ptrdiff_t>(0, std::ssize(lines) - kLines) : 0;
        const auto end = std::min<std::ptrdiff_t>(std::ssize(lines), first + kLines);
        int y = d.y1 + 26;
        for (auto i = first; i < end; ++i) {
            c.text(d.x1 + 12, y, lines.at(static_cast<std::size_t>(i)), kText, th.text);
            y += line_h;
        }
        if (typing) {
            const int caret = d.x1 + 12 + c.text_width(lines.back(), kText) + 1;
            const int top = y - line_h;
            c.fill_rect(caret, top + 2, caret + 2, top + c.line_height(kText) - 2, th.accent);
        }
    }
    // Сложность — щелчком по строке: метка и слово справа, как у
    // переключателя опции.
    const Rect r = core::about_row(core::AboutRow::Difficulty);
    const int ty = r.y1 + (r.y2 - r.y1 - c.line_height(kText)) / 2;
    c.fill_round_rect(r, 8, 8, th.row);
    c.text(r.x1 + 12, ty, core::tr("Сложность"), kText, th.text);
    const std::string_view word = core::difficulty_name(about.difficulty);
    const int wx = r.x2 - 12 - c.text_width(word, kText);
    c.text(wx, ty, word, kText,
           about.difficulty == core::Difficulty::None ? th.text_dim : th.accent);
    const int marks = static_cast<int>(about.difficulty) * 9;
    difficulty_mark(c, th, wx - 8 - marks, (r.y1 + r.y2) / 2, about.difficulty);
    ai_field(c, th, core::about_row(core::AboutRow::Tags), "Метки:", menu.tags_input(),
             core::trf("до {} через запятую", core::kMaxTags), focus == core::AboutField::Tags);
    ai_field(c, th, core::about_row(core::AboutRow::Author), "Автор:", about.author,
             core::tr("не указан"), focus == core::AboutField::Author);
    // Версия — сама: растёт, когда «Сохранить» меняет этапы.
    const Rect v = core::about_row(core::AboutRow::Version);
    const int vy = v.y1 + (v.y2 - v.y1 - c.line_height(kText)) / 2;
    c.text(v.x1 + 12, vy, core::trf("Версия {}", menu.draft_version()), kText, th.text);
    const std::string_view grows = core::tr("растёт, когда «Сохранить» меняет этапы");
    c.text(v.x2 - 12 - c.text_width(grows, kText), vy, grows, kText, th.text_dim);
    c.text_centered(v.x1, v.y2 + 8, v.x2, v.y2 + 30,
                    core::tr("Сложность и метки — фильтр списка в меню"), kText, th.text_dim);
}

void render_editor(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect p = core::constructor_panel();
    panel_back(c, th, p);
    // Имя — поле вверху: набирается сразу, курсор — за последним знаком;
    // набор в поле «О сценарии» — без курсора и рамки у имени.
    const bool name_typed = menu.editor_view() != core::EditorView::About ||
                            menu.about_field() == core::AboutField::None;
    const Rect field = core::editor_name();
    c.fill_round_rect(field, 8, 8, th.row);
    if (name_typed) c.stroke_round_rect(field, 8, 8, {.color = th.accent});
    const std::string_view label = core::tr("Сценарий: ");
    const int ty = field.y1 + (field.y2 - field.y1 - c.line_height(kText)) / 2;
    c.text(field.x1 + 12, ty, label, kText, th.label);
    const int name_x = field.x1 + 12 + c.text_width(label, kText);
    const std::string& name = menu.draft_name();
    c.text(name_x, ty, name, kTextBold, th.text);
    const int caret = name_x + c.text_width(name, kTextBold) + 1;
    if (name_typed) c.fill_rect(caret, field.y1 + 6, caret + 2, field.y2 - 6, th.accent);
    // «Конструктор» (D-110): записать и открыть вкладкой; без имени —
    // записать нельзя, бледнее.
    const Rect studio = core::editor_studio();
    c.fill_round_rect(studio, 8, 8, menu.can_save(false) ? th.control : faded(th.control, 0.4));
    c.text_centered(studio, core::tr("Конструктор"), kText, th.text);

    const core::MeasureOptions& o = menu.draft();
    render_presets_line(c, th, menu);
    render_stage_tabs(c, th, menu);
    if (menu.editor_view() == core::EditorView::Transition) render_transition(c, th, menu);
    if (menu.editor_view() == core::EditorView::Ai) render_ai(c, th, menu.ai(), core::ai_area());
    if (menu.editor_view() == core::EditorView::About) render_about(c, th, menu);
    const std::vector<core::OptionRow> rows = menu.editor_view() == core::EditorView::Options
                                                  ? core::shown_rows(o)
                                                  : std::vector<core::OptionRow>{};
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const core::OptionRow row = rows.at(static_cast<std::size_t>(r));
        const Rect box = core::constructor_row(r);
        c.fill_round_rect(box, 8, 8, th.row);
        const int row_y = box.y1 + (box.y2 - box.y1 - c.line_height(kText)) / 2;
        c.text(box.x1 + 12, row_y, core::option_label(o, row), kText, th.text);
        const std::string value = core::option_value(o, row);
        if (core::option_toggles(row)) {
            c.text(box.x2 - 12 - c.text_width(value, kText), row_y, value, kText, th.accent);
            continue;
        }
        const Rect minus = core::constructor_minus(r);
        const Rect plus = core::constructor_plus(r);
        steppers(c, th, minus, plus);
        c.text_centered(minus.x2, box.y1, plus.x1, box.y2, value, kText, th.text);
    }
    // Кнопки: «Начать» — без записи; записать нельзя — бледнее. У нового
    // сценария — только «Начать» и «Сохранить».
    const auto button = [&](core::EditorButton b, std::string_view text, core::Rgba color,
                            bool active) {
        const Rect r = core::editor_button(b);
        c.fill_round_rect(r, 10, 10, active ? color : faded(color, 0.4));
        c.text_centered(r, core::tr(text), kTextBold, th.text);
    };
    button(core::EditorButton::Start, "Начать", th.good, true);
    button(core::EditorButton::Save, "Сохранить", th.control, menu.can_save(false));
    if (menu.editing()) {
        button(core::EditorButton::SaveNew, "Сохранить новым", th.control, menu.can_save(true));
        button(core::EditorButton::Delete, "Удалить", th.warn, true);
    }
    panel_footer(c, th, p,
                 menu.editor_view() == core::EditorView::Ai
                     ? "Enter — отправить · Ctrl+V — вставить · Esc — закрыть"
                     : "«Начать» — без записи · Enter — сохранить · Esc — закрыть");
    // Открытый список — поверх строк и кнопок.
    if (menu.presets_open()) render_presets_list(c, th, menu);
}

void render_wizard(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect p = core::constructor_panel();
    panel_back(c, th, p);
    const core::Wizard& w = menu.wizard();
    // Вкладки шагов: нынешний — ярче; щелчок — к шагу.
    for (int s = 0; s < core::kWizardSteps; ++s) {
        const Rect r = core::wizard_step_tab(s);
        const bool on = static_cast<int>(w.step()) == s;
        c.fill_round_rect(r, 8, 8, on ? th.accent : th.row);
        c.text_centered(r, core::wizard_step_name(static_cast<core::WizardStep>(s)), kText,
                        on ? th.background : th.text);
    }
    const Rect q = core::wizard_question();
    c.text_left(q.x1, q.y1, q.x2, q.y2, w.question(), kTitle, th.text);
    // Ответы плитками: выбранный — цветом выбора, с пояснением ниже.
    const std::vector<core::WizardAnswer> answers = w.answers();
    const std::optional<int> chosen = w.chosen();
    for (int i = 0; i < static_cast<int>(answers.size()); ++i) {
        const Rect r = core::wizard_answer(i);
        const bool on = chosen == i;
        c.fill_round_rect(r, 10, 10, on ? th.control : th.row);
        if (on) c.stroke_round_rect(r, 10, 10, {.color = th.accent, .width = 2});
        c.text_centered(r, answers.at(static_cast<std::size_t>(i)).label, on ? kTextBold : kText,
                        on ? th.text : th.text_dim);
    }
    if (chosen) {
        const Rect h = core::wizard_hint(static_cast<int>(answers.size()));
        c.text_left(h.x1, h.y1, h.x2, h.y2, answers.at(static_cast<std::size_t>(*chosen)).hint,
                    kText, th.text_dim);
    }
    // Под предпросмотром — что он показывает и что соберётся.
    std::string caption(core::tr(w.step() == core::WizardStep::Harder && w.stage().adapt.active()
                                     ? "Так выглядит трудная ступень"
                                     : "Так выглядит замер"));
    if (w.warmup()) caption += core::trf(" · с разминкой {} с", core::kWarmupS);
    c.text_centered(core::wizard_caption(), caption, kText, th.text_dim);
    // Строки шага — как в конструкторе: переключатель — значение справа,
    // иначе «−»/«+».
    const std::vector<core::WizardRow> rows = w.rows();
    for (int r = 0; r < static_cast<int>(rows.size()) && r < core::kWizardRows; ++r) {
        const core::WizardRow& row = rows.at(static_cast<std::size_t>(r));
        const Rect box = core::wizard_row(r);
        c.fill_round_rect(box, 8, 8, th.row);
        const int row_y = box.y1 + (box.y2 - box.y1 - c.line_height(kText)) / 2;
        c.text(box.x1 + 12, row_y, w.label(row), kText, th.text);
        const std::string value = w.value(row);
        if (core::Wizard::toggles(row)) {
            c.text(box.x2 - 12 - c.text_width(value, kText), row_y, value, kText, th.accent);
            continue;
        }
        const Rect minus = core::wizard_minus(r);
        const Rect plus = core::wizard_plus(r);
        steppers(c, th, minus, plus);
        c.text_centered(minus.x2, box.y1, plus.x1, box.y2, value, kText, th.text);
    }
    const auto button = [&](core::WizardButton b, std::string_view text, core::Rgba color,
                            bool active) {
        const Rect r = core::wizard_button(b);
        c.fill_round_rect(r, 10, 10, active ? color : faded(color, 0.4));
        c.text_centered(r, core::tr(text), kTextBold, th.text);
    };
    const bool first = w.step() == core::WizardStep::Skill;
    button(core::WizardButton::Back, first ? "Пустой редактор" : "Назад", th.control, true);
    button(core::WizardButton::Editor, "В редактор", th.control, true);
    if (w.last())
        button(core::WizardButton::Next, "Начать", th.good, menu.wizard_can_start());
    else
        button(core::WizardButton::Next, "Дальше", th.good, true);
    panel_footer(c, th, p,
                 w.last() && !menu.wizard_can_start()
                     ? "Список сценариев полон — удали лишний"
                     : "Enter — дальше · Backspace — назад · Esc — закрыть");
}

void render_catalog(Canvas& c, const core::Theme& th, const core::Profile& profile,
                    const core::Menu& menu) {
    const Rect p = core::constructor_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 8, "Каталог упражнений");
    const std::vector<core::Scenario>& entries = menu.catalog();
    const std::vector<int> items = menu.catalog_items();
    filter_bar(c, th, core::catalog_filter_box(), menu.catalog_filter(), "все упражнения",
               static_cast<int>(items.size()), static_cast<int>(entries.size()));
    // Строки — как список меню: цвет по виду замера, выбранная — плотнее и
    // в рамке; слева — метка сложности, справа «✓» — закреплён (D-109).
    const int first = menu.catalog_scroll();
    const int rows = std::min(core::kCatalogRows, static_cast<int>(items.size()) - first);
    for (int r = 0; r < rows; ++r) {
        const int row = first + r;
        const int i = items.at(static_cast<std::size_t>(row));
        const core::Scenario& s = entries.at(static_cast<std::size_t>(i));
        const Rect b = core::catalog_row(r);
        const bool on = i == menu.catalog_entry();
        const core::Rgba color =
            th.presets.at(static_cast<std::size_t>(core::preset_like(core::main_options(s))));
        c.fill_round_rect(b, 8, 8, with_alpha(color, on ? 255 : 120));
        if (on) c.stroke_round_rect(b, 8, 8, {.color = th.text, .width = 2});
        const int x = difficulty_mark(c, th, b.x1 + 6, (b.y1 + b.y2) / 2, s.about.difficulty) + 6;
        const int ty = b.y1 + (b.y2 - b.y1 - c.line_height(kText)) / 2;
        constexpr int kMarkW = 22;
        c.text(x, ty, fit_text(c, core::scenario_title(s), b.x2 - kMarkW - x), kText, th.text);
        if (core::is_pinned(profile, core::preset_id(i)))
            c.text_centered(b.x2 - kMarkW, b.y1, b.x2 - 4, b.y2, "✓", kText, th.text);
    }
    list_bar(c, th, core::catalog_track(), first, core::kCatalogRows,
             static_cast<int>(items.size()));
    // Выбранное: имя, сложность и метки, описание, этапы словами.
    const int entry = menu.catalog_entry();
    const core::Scenario& s = entries.at(static_cast<std::size_t>(entry));
    const Rect info = core::catalog_info();
    const int width = info.x2 - info.x1;
    int y = info.y1;
    c.text(info.x1, y, fit_text(c, core::scenario_title(s), width, kTextBold), kTextBold, th.text);
    y += c.line_height(kTextBold) + 2;
    const int x = difficulty_mark(c, th, info.x1, y + c.line_height(kText) / 2, s.about.difficulty);
    std::string about(core::difficulty_name(s.about.difficulty));
    if (!s.about.tags.empty()) about += " · " + core::tags_text(s.about.tags);
    c.text(x + 6, y, fit_text(c, about, info.x2 - x - 6), kText, th.text_dim);
    y += c.line_height(kText) + 6;
    // Описание и этапы — пока есть место; не влезло — «…».
    std::vector<std::pair<std::string, core::Rgba>> lines;
    for (std::string& line : c.wrap(core::catalog_description(entry), kText, width))
        lines.emplace_back(std::move(line), th.text);
    lines.emplace_back(core::tr("Этапы:"), th.label);
    for (const std::string& stage : core::stages_in_words(s))
        for (std::string& line : c.wrap(stage, kText, width))
            lines.emplace_back(std::move(line), th.text_dim);
    const int line_h = c.line_height(kText);
    const auto fit = static_cast<std::size_t>(std::max(0, (info.y2 - y) / line_h));
    if (lines.size() > fit && fit > 0) {
        lines.resize(fit);
        lines.back().first = fit_text(c, lines.back().first + " …", width);
    }
    for (const auto& [line, color] : lines) {
        c.text(info.x1, y, line, kText, color);
        y += line_h;
    }
    const auto button = [&](core::CatalogButton b, std::string_view text, core::Rgba color,
                            bool active) {
        const Rect r = core::catalog_button(b);
        c.fill_round_rect(r, 10, 10, active ? color : faded(color, 0.4));
        c.text_centered(r, core::tr(text), kTextBold, th.text);
    };
    const bool pinned = menu.catalog_pinned();
    const bool room = menu.catalog_has_room();
    button(core::CatalogButton::Add, pinned ? "Открепить" : "Закрепить", th.good, true);
    button(core::CatalogButton::AddCopy, "Копировать к себе", th.control, room);
    button(core::CatalogButton::Close, "Закрыть", th.control, true);
    panel_footer(c, th, p,
                 room ? "↑ ↓ — выбор · Enter — закрепить · Esc — закрыть"
                      : "Список сценариев полон — удали лишний");
}

void filter_bar(Canvas& c, const core::Theme& th, const Rect& r, const core::ListFilter& f,
                std::string_view all, int shown, int total) {
    c.fill_round_rect(r, 6, 6, th.row);
    const int ty = r.y1 + (r.y2 - r.y1 - c.line_height(kText)) / 2;
    const std::string_view label = core::tr("Фильтр: ");
    int x = r.x1 + 10;
    c.text(x, ty, label, kText, th.label);
    x += c.text_width(label, kText);
    std::string value;
    switch (f.kind) {
        case core::ListFilter::Kind::All: value = core::tr(all); break;
        case core::ListFilter::Kind::Difficulty:
            x = difficulty_mark(c, th, x, (r.y1 + r.y2) / 2, f.difficulty) + 4;
            value = core::difficulty_name(f.difficulty);
            break;
        case core::ListFilter::Kind::Tag: value = core::trf("метка «{}»", f.tag); break;
    }
    const std::string count =
        f.kind == core::ListFilter::Kind::All ? std::string{} : core::trf("{} из {}", shown, total);
    const int count_w = count.empty() ? 0 : c.text_width(count, kText) + 10;
    c.text(x, ty, fit_text(c, value, r.x2 - 10 - count_w - x), kText, th.text);
    if (!count.empty())
        c.text(r.x2 - 10 - c.text_width(count, kText), ty, count, kText, th.text_dim);
}

namespace {

/// Меры замера строкой — как в «Истории» (D-38): главная и что к ней.
std::string run_measures(const core::GameSummary& g) {
    std::string text;
    // У 3D промахи — и фальстарты, и выстрелы мимо: подпись — как в
    // панели замера.
    // Реакция — чистая (D-75); замер, где вычесть было нечего, —
    // с пометкой.
    if (core::primary_of(g.options) == core::Primary::Hold) {
        // Стрейф (D-103): удержание, возврат после разворота, пропуски.
        text += core::trf("удержание {} %", one_decimal(g.hold_pct));
        text += g.return_ms > 0.0 ? core::trf(", возврат {:.0f} мс", g.return_ms)
                                  : std::string(core::tr(", возврат —"));
        text += core::trf(", пропущено {}", g.expired);
    } else if (g.options.stimulus == core::Stimulus::Peek) {
        text += core::trf("{:.0f} мс, промахов {}", g.median_net_ms, g.misses);
        // Префайр (D-67) и признаки (D-86): средний угол наводки; ложные
        // признаки и выстрелы после них.
        if (g.options.prefire || g.options.cue)
            text += core::trf(", наводка {:.1f}°", g.aim_angle_deg);
        if (g.options.cue)
            text += core::trf(", ложных {} (выстрелов {})", g.cue_false, g.cue_false_clicks);
    } else if (core::lower_is_better(g.options)) {
        text += core::trf("{:.0f} мс, фальстартов {}", g.median_net_ms, g.misses - g.choice_errors);
        // Ошибки выбора кнопки (D-84).
        if (g.options.choice != core::Buttons::Left)
            text += core::trf(", ошибок выбора {}", g.choice_errors);
        // Пустые пробы (D-83): сколько их было и щелчков в них.
        if (g.options.catch_trials)
            text += core::trf(", пустых {} (щелчков {})", g.catch_trials, g.catch_clicks);
        // Ложные подсказки (D-86).
        if (g.options.cue)
            text += core::trf(", ложных {} (щелчков {})", g.cue_false, g.cue_false_clicks);
    } else {
        text +=
            core::trf("{} очков, {}%, {:.0f} мс", g.score, one_decimal(g.accuracy), g.avg_net_ms);
    }
    if (g.hits > 0 && !core::deducted(g)) text += core::tr(" · без вычета");
    // Поправка набора оборудования (D-89).
    if (g.correction_ms > 0.0)
        text += core::trf(" · поправка −{} мс", one_decimal(g.correction_ms));
    // Поле замера — если не 800×600 (D-52).
    if (g.field != core::Field{}) text += core::trf(" · поле {}×{}", g.field.w, g.field.h);
    return text;
}

std::string run_when(const core::RunRecord& r) {
    return std::format("{:02}.{:02} {:02}:{:02}", r.when.day, r.when.month, r.when.hour,
                       r.when.minute);
}

/// Треугольник «▶» с центром (cx, cy): есть реплей (D-39).
void play_mark(Canvas& c, int cx, int cy, core::Rgba color) {
    const std::array<IntPoint, 3> play{{{cx - 4, cy - 7}, {cx + 7, cy}, {cx - 4, cy + 7}}};
    c.fill_polygon(play, color);
}

/// «Все наборы» «Истории» (D-90): наборы параметров, свежие первыми, —
/// рекорд, среднее за N, замеров; у набора с реплеем — «▶», щелчок
/// проигрывает его (D-39). Есть ли реплей — true хоть у одного.
bool render_sets(Canvas& c, const core::Theme& th, const core::Profile& profile,
                 const PlayerFiles& files, int scroll) {
    const Rect p = core::history_panel();
    const std::vector<core::ComboStats> all =
        core::all_combo_stats(profile.runs, profile.settings.average_runs);
    bool any_replay = false;
    const auto total = static_cast<int>(all.size());
    for (int i = 0; i < std::min(core::kHistoryRows, total - scroll); ++i) {
        const int at = scroll + i;
        const core::ComboStats& st = all.at(static_cast<std::size_t>(at));
        const Rect row = core::history_row(i);
        const bool replay = files.has_record(profile, st.options);
        any_replay = any_replay || replay;
        c.fill_round_rect(row, 8, 8, th.row);
        if (replay) play_mark(c, row.x1 + 14, (row.y1 + row.y2) / 2, th.good);
        // Имя — сценария списка с теми же параметрами (D-65); длинные опции
        // — с «…»: строка одна.
        c.text_centered(row.x1 + 28, row.y1, row.x2 - 8, row.y1 + 19,
                        fit_text(c,
                                 std::format("{}: {}", core::run_title(profile, st.options),
                                             core::describe_short(st.options)),
                                 row.x2 - 8 - row.x1 - 28),
                        kText, th.text);
        const std::string best =
            st.best
                ? primary_text(st.options, core::primary_value(profile.runs.at(*st.best).summary))
                : "—";
        c.text_centered(
            row.x1 + 28, row.y1 + 19, row.x2 - 8, row.y2,
            core::trf("рекорд {} · среднее за {}: {} · замеров: {}", best, st.average.runs,
                      st.average.primary ? primary_text(st.options, *st.average.primary)
                                         : std::string("—"),
                      st.runs),
            kText, th.gold);
    }
    if (all.empty())
        c.text_centered(p.x1, p.y1 + 150, p.x2, p.y1 + 180, core::tr("Пока нет замеров"), kText,
                        th.text_dim);
    list_bar(c, th, core::history_track(), scroll, core::kHistoryRows, total);
    return any_replay;
}

}  // namespace

namespace {

// Ступень «Усложнять» на странице (D-100) вместо рекорда сценария — у
// этапа набора страницы, иначе у первого этапа с правилом: «Ступень 3/5 ·
// лучшая 4»; значение опции — в строке параметров выше.
std::string page_steps(const core::Scenario& sc, const core::MeasureOptions& o) {
    const std::optional<core::SetPlace> at = core::set_place(sc, o);
    std::size_t stage = at ? static_cast<std::size_t>(at->stage) : 0;
    if (!sc.stages.at(stage).adapt.active()) {
        const auto first =
            std::ranges::find_if(sc.stages, [](const core::Stage& s) { return s.adapt.active(); });
        if (first == sc.stages.end()) return {};
        stage = static_cast<std::size_t>(first - sc.stages.begin());
    }
    const core::AdaptState a = core::adapt_state(sc, static_cast<int>(stage));
    return core::trf("Ступень {}/{} · лучшая {}", a.step, sc.stages.at(stage).adapt.steps,
                     a.best > 0 ? std::to_string(a.best) : std::string("—"));
}

}  // namespace

namespace {

/// «О сценарии» на странице (D-102): сложность меткой и словом, метки,
/// версия и автор — что задано; ниже — описание игрока целиком.
void render_page_about(Canvas& c, const core::Theme& th, const core::ScenarioAbout& about) {
    const Rect r = core::page_about();
    int x = r.x1;
    const int cy = r.y1 + c.line_height(kText) / 2;
    std::vector<std::string> parts;
    if (about.difficulty != core::Difficulty::None) {
        x = difficulty_mark(c, th, x, cy, about.difficulty) + 4;
        parts.push_back(core::trf("сложность: {}", core::difficulty_name(about.difficulty)));
    }
    if (!about.tags.empty()) parts.push_back(core::trf("метки: {}", core::tags_text(about.tags)));
    parts.push_back(core::trf("версия {}", about.version));
    if (!about.author.empty()) parts.push_back(core::trf("автор: {}", about.author));
    std::string line;
    for (const std::string& part : parts)
        line += (line.empty() ? "" : " · ") + part;
    c.text(x, r.y1, fit_text(c, line, r.x2 - x), kText, th.label);
    if (about.description.empty()) return;
    c.text_left(r.x1, r.y1 + c.line_height(kText) + 2, r.x2, r.y2, about.description, kText,
                th.text);
}

}  // namespace

// Страница сценария (D-90): параметры, рекорд с датой и «▶», среднее за N,
// лучшие замеры слева, все его замеры справа — листаются; у замеров с
// реплеем — «▶» и «☆/★», «Все / Избранные», «Хранить последних» (D-95).
void render_page(Canvas& c, const core::Theme& th, const core::Profile& profile,
                 const PlayerFiles& files, const core::Menu& menu) {
    const Rect p = core::page_panel();
    const int scroll = menu.page_scroll();
    const core::Scenario* found = core::find_scenario(profile, menu.page_scenario());
    if (found == nullptr) return;
    const core::Scenario& sc = *found;
    const core::MeasureOptions o = menu.page_options();
    panel_back(c, th, p);
    // Имя — между краями, справа — «Экспорт» своего (D-97, D-109).
    c.text_centered(p.x1 + 140, p.y1 + 10, p.x2 - 140, p.y1 + 44,
                    fit_text(c, core::scenario_title(sc), p.x2 - p.x1 - 280, kTitle), kTitle,
                    th.text);
    if (sc.id > 0) {
        const Rect export_button = core::page_export();
        c.fill_round_rect(export_button, 8, 8, th.control);
        c.text_centered(export_button, core::tr("Экспорт"), kText, th.text);
    }
    // Параметры — все опции замера (D-38), до двух строк; у составного
    // сценария — набора страницы, с его этапом и «◀»/«▶» (D-97).
    std::string params = core::describe_short(o);
    const bool staged = core::composite(sc.stages);
    if (staged) {
        const core::SetPlace at = core::set_place(sc, o).value_or(core::SetPlace{});
        const bool variants = sc.stages.at(static_cast<std::size_t>(at.stage)).variants.size() > 1;
        params = (variants ? core::trf("Этап {} · вариант {}: ", at.stage + 1, at.variant + 1)
                           : core::trf("Этап {}: ", at.stage + 1)) +
                 params;
    }
    const int margin = core::scenario_sets(sc).size() > 1 ? 60 : 20;
    if (margin > 20) {
        for (const auto& [r, mark] :
             {std::pair{core::page_set_prev(), "◀"}, std::pair{core::page_set_next(), "▶"}}) {
            c.fill_round_rect(r, 6, 6, th.control);
            c.text_centered(r, mark, kText, th.text);
        }
    }
    c.text_centered(p.x1 + margin, p.y1 + 46, p.x2 - margin, p.y1 + 86, params, kText, th.text_dim);
    render_page_about(c, th, sc.about);
    // Итог составного сценария — под лучшими замерами: рекорд и сколько
    // пройдено (D-97).
    if (staged) {
        const std::string key = core::scenario_key(sc.stages);
        const std::optional<std::size_t> best = core::scenario_record(profile.scenario_runs, key);
        const core::ScenarioCounts counts = core::scenario_counts(profile.scenario_runs, key);
        const Rect t = core::page_totals();
        c.text(
            t.x1, t.y1,
            fit_text(c,
                     core::has_adaptation(sc.stages) ? page_steps(sc, o)
                     : best ? core::trf("Рекорд сценария: {:.0f} мс",
                                        profile.scenario_runs.at(*best).median_net_ms.value_or(0.0))
                            : std::string(core::tr("Рекорда сценария пока нет")),
                     t.x2 - t.x1),
            kText, th.gold);
        c.text(t.x1, t.y1 + 22, core::trf("Пройден: {} из {}", counts.passed, counts.runs), kText,
               th.text_dim);
    }
    const int n = profile.settings.average_runs;
    const core::ComboStats st = core::combo_stats(profile.runs, o, n);
    const std::string_view measure = primary_name(o);
    std::string record = core::trf("Рекорд ({}): —", measure);
    if (st.best) {
        const core::RunRecord& best = profile.runs.at(*st.best);
        record = core::trf("Рекорд ({}): {} · {}", measure,
                           primary_text(o, core::primary_value(best.summary)), run_when(best));
    }
    const Rect stats = core::page_stats();
    c.text(stats.x1, stats.y1, record, kText, th.gold);
    c.text(stats.x1, stats.y1 + 22,
           core::trf("Среднее за {}: {} · замеров: {}", st.average.runs > 0 ? st.average.runs : n,
                     st.average.primary ? primary_text(o, *st.average.primary) : std::string("—"),
                     st.runs),
           kText, th.text);
    // «▶ Реплей рекорда» — только когда он есть (D-39).
    const bool replay = st.best && files.has_record(profile, o);
    if (replay) {
        const Rect b = core::page_replay();
        c.fill_round_rect(b, 8, 8, th.control);
        c.text_centered(b, core::tr("▶ Реплей рекорда"), kText, th.text);
    }
    const std::vector<std::size_t> runs = menu.page_runs();
    const core::ScenarioReplays replays = menu.page_replays();
    // «Все» и «Избранные» (D-95): выбранный — ярче.
    for (int tab = 0; tab < 2; ++tab) {
        const Rect r = core::page_filter(tab);
        const bool on = menu.page_favorites() == (tab == 1);
        c.fill_round_rect(r, 6, 6, on ? th.control : th.row);
        c.text_centered(r, core::tr(tab == 0 ? "Все" : "★ Избранные"), kText,
                        on ? th.text : th.text_dim);
    }
    // «Хранить последних: N» — реплеев последних замеров сценария.
    const Rect keep = core::page_keep();
    const Rect minus = core::page_keep_minus();
    const Rect plus = core::page_keep_plus();
    c.text(keep.x1, keep.y1 + 3, core::tr("Хранить реплеев последних замеров:"), kText,
           th.text_dim);
    steppers(c, th, minus, plus);
    c.text_centered(minus.x2, keep.y1, plus.x1, keep.y2, std::to_string(sc.keep), kText, th.text);
    if (runs.empty() && core::combo_runs(profile.runs, o).empty()) {
        c.text_centered(p.x1, p.y1 + 250, p.x2, p.y1 + 280, core::tr("Пока нет замеров"), kText,
                        th.text_dim);
    } else {
        const Rect best0 = core::page_best_row(0);
        const Rect run0 = core::page_run_row(0);
        c.text(best0.x1, best0.y1 - 26, core::tr("Лучшие замеры"), kTextBold, th.label);
        c.text(run0.x1, run0.y1 - 26,
               core::tr(menu.page_favorites() ? "Избранные реплеи" : "Все замеры сценария"),
               kTextBold, th.label);
        const std::vector<std::size_t> top = core::best_runs(profile.runs, o, core::kPageBest);
        for (int i = 0; i < static_cast<int>(top.size()); ++i) {
            const Rect r = core::page_best_row(i);
            const core::RunRecord& run = profile.runs.at(top.at(static_cast<std::size_t>(i)));
            c.fill_round_rect(r, 6, 6, th.row);
            c.text_centered(
                r.x1 + 8, r.y1, r.x2 - 8, r.y2,
                std::format("{}. {} · {}", i + 1, primary_text(o, core::primary_value(run.summary)),
                            run_when(run)),
                kText, i == 0 ? th.gold : th.text);
        }
        const auto total = static_cast<int>(runs.size());
        for (int i = 0; i < std::min(core::kPageRows, total - scroll); ++i) {
            const Rect r = core::page_run_row(i);
            const int at = scroll + i;
            const core::RunRecord& run = profile.runs.at(runs.at(static_cast<std::size_t>(at)));
            const std::string text =
                std::format("{}  {}", run_when(run), run_measures(run.summary));
            // Замер с реплеем в каталоге сценария: «▶» — смотреть, «☆/★» —
            // избранное (D-95).
            const core::ReplayEntry* entry = replays.find(run.when);
            const int room = r.x2 - r.x1 - (entry != nullptr ? 56 : 0);
            c.text(r.x1, r.y1 + 2, fit_text(c, text, room), kText, th.text);
            if (entry == nullptr) continue;
            const Rect play = core::page_run_play(i);
            const Rect star = core::page_run_star(i);
            play_mark(c, (play.x1 + play.x2) / 2, (play.y1 + play.y2) / 2, th.good);
            c.text_centered(star, entry->favorite ? "★" : "☆", kText,
                            entry->favorite ? th.gold : th.text_dim);
        }
        if (runs.empty())
            c.text_centered(run0.x1, run0.y1 + 40, run0.x2, run0.y1 + 64,
                            core::tr("Нет избранных: ☆ у замера с реплеем"), kText, th.text_dim);
        list_bar(c, th, core::page_track(), scroll, core::kPageRows, total);
    }
    panel_footer(c, th, p, "Esc или клик вне панели — в меню");
}

void render_achievements(Canvas& c, const core::Theme& th, const core::Profile& profile) {
    const Rect p = core::achievements_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 14, "Достижения");
    for (int i = 0; i < core::kAchievementCount; ++i) {
        const int y = p.y1 + 52 + i * 46;
        const auto at = static_cast<std::size_t>(i);
        const core::Rgba col = profile.achievements.at(at) ? th.gold : faded(th.text_dim, 0.6);
        c.fill_round_rect(p.x1 + 16, y, p.x2 - 16, y + 42, 8, 8, th.row);
        c.text_centered(p.x1 + 26, y + 2, p.x2 - 26, y + 21,
                        core::tr(core::kAchievements.at(at).name), kText, col);
        c.text_centered(p.x1 + 26, y + 21, p.x2 - 26, y + 40,
                        core::tr(core::kAchievements.at(at).description), kText, th.text_dim);
    }
    panel_footer(c, th, p, "Клик — закрыть");
}

// Замеры, свежие сверху: меры и строкой ниже — параметры (D-38); листаются;
// вкладка «Все наборы» — наборы с рекордом (D-90); экспорт CSV (D-33).
void render_history(Canvas& c, const core::Theme& th, const core::Profile& profile,
                    const PlayerFiles& files, std::string_view file_name, bool sets, int scroll) {
    const Rect p = core::history_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 6, "История");
    const std::array<std::string, 2> tabs{
        core::trf("Замеры: {}", profile.runs.size()),
        core::trf("Все наборы: {}",
                  core::all_combo_stats(profile.runs, profile.settings.average_runs).size())};
    for (int i = 0; i < 2; ++i) {
        const Rect t = core::history_tab(i);
        const bool on = sets == (i == 1);
        c.fill_round_rect(t, 8, 8, on ? th.control : th.row);
        c.text_centered(t, tabs.at(static_cast<std::size_t>(i)), kText, on ? th.text : th.text_dim);
    }
    bool any_replay = false;
    if (sets) {
        any_replay = render_sets(c, th, profile, files, scroll);
    } else {
        const auto& runs = profile.runs;
        const auto total = static_cast<int>(runs.size());
        for (int i = 0; i < std::min(core::kHistoryRows, total - scroll); ++i) {
            const int at = total - 1 - scroll - i;
            const core::RunRecord& r = runs.at(static_cast<std::size_t>(at));
            const core::GameSummary& g = r.summary;
            const Rect row = core::history_row(i);
            const std::string text = std::format(
                "{}  {}  {}", run_when(r), core::run_title(profile, g.options), run_measures(g));
            c.text_centered(row.x1, row.y1, row.x2, row.y1 + 19, fit_text(c, text, row.x2 - row.x1),
                            kText, th.text);
            // Параметры — все опции замера (D-38); длинные — с «…».
            c.text_centered(row.x1, row.y1 + 19, row.x2, row.y2,
                            fit_text(c, core::describe_short(g.options), row.x2 - row.x1), kText,
                            th.text_dim);
        }
        list_bar(c, th, core::history_track(), scroll, core::kHistoryRows, total);
    }
    // «Экспорт в CSV» — в папку сохранений (D-33).
    const Rect export_button = core::history_export();
    c.fill_round_rect(export_button, 8, 8, th.control);
    c.text_centered(export_button, core::tr("Экспорт в CSV"), kText, th.text);
    c.text_centered(export_button.x2 + 10, export_button.y1, p.x2 - 10, export_button.y2, file_name,
                    kText, th.text_dim);
    // Щелчок по набору без «▶» просит реплей, которого нет: подсказка — только
    // при реплеях.
    panel_footer(c, th, p,
                 any_replay ? "Клик по набору с ▶ — реплей рекорда · вне панели — закрыть"
                            : "Клик вне панели — закрыть");
}

void render_profiles(Canvas& c, const core::Theme& th, int current) {
    const Rect p = core::profiles_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 14, "Профили");
    for (int n = 1; n <= core::kProfileCount; ++n) {
        const Rect row = core::profile_row(n);
        c.fill_round_rect(row, 8, 8, n == current ? faded(th.accent, 0.8) : th.row);
        c.text_centered(row, core::trf("Профиль {}", n), kText, th.text);
    }
    panel_footer(c, th, p, "Клик по профилю — переключить");
}

void render_quit(Canvas& c, const core::Theme& th) {
    constexpr int kHalfW = 180;
    constexpr int kHalfH = 52;
    const Rect plate{kW / 2 - kHalfW, kH / 2 - kHalfH, kW / 2 + kHalfW, kH / 2 + kHalfH};
    panel_back(c, th, plate);
    panel_title(c, th, plate, 18, "Выйти из программы?");
    panel_footer(c, th, plate, "Enter — выйти · Esc — остаться");
}

namespace {

// Абзац от левого края с переносом по ширине; возвращает его низ с
// отступом.
int paragraph(Canvas& c, int x1, int y, int x2, std::string_view s, Font font, core::Rgba color) {
    const int h = c.text_lines(s, font, x2 - x1) * c.line_height(font);
    c.text_left(x1, y, x2, y + h, s, font, color);
    return y + h + 6;
}

std::string_view verdict_text(core::HealthVerdict v) {
    switch (v) {
        case core::HealthVerdict::Usual: return "Как обычно";
        case core::HealthVerdict::Worse: return "Хуже обычного";
        case core::HealthVerdict::MuchWorse: return "Заметно хуже обычного";
        case core::HealthVerdict::Better: return "Лучше обычного";
        case core::HealthVerdict::MuchBetter: return "Заметно лучше обычного";
        case core::HealthVerdict::NoVerdict: break;
    }
    return "Без оценки";
}

// Тексты по узору мер (М10, docs/research/REACTION_HEALTH.md).
std::string_view note_text(core::HealthNote n) {
    switch (n) {
        case core::HealthNote::InNorm: return "В пределах вашей обычной нормы.";
        case core::HealthNote::SlowAndLapses:
            return "Больше медленных ответов и провалов внимания. Так бывает при недосыпе, в "
                   "непривычное время суток, при усталости, после алкоголя, при простуде.";
        case core::HealthNote::FastestSlower:
            return "Медленнее самые быстрые ответы: усталость, холодные руки, другая поза или "
                   "мышь.";
        case core::HealthNote::ManyFalseStarts:
            return "Много нажатий наугад — скорость сегодня ненадёжна.";
        case core::HealthNote::Faster:
            return "Быстрее нормы. Так бывает после кофе, разминки и с опытом; «быстрее» не "
                   "значит «здоровее».";
        case core::HealthNote::OddHour:
            return "Непривычное для этой нормы время — сравнение грубее.";
    }
    return "";
}

std::string_view cause_text(core::HealthCause c) {
    switch (c) {
        case core::HealthCause::ShortSleep:
            return "Вы отметили короткий сон — это частая причина медленной реакции.";
        case core::HealthCause::Alcohol:
            return "Вы отметили алкоголь за сутки — он замедляет реакцию.";
        case core::HealthCause::Unwell:
            return "Вы отметили, что нездоровится, — в такие дни реакция медленнее.";
    }
    return "";
}

std::string_view flaw_text(core::HealthFlaw f) {
    switch (f) {
        case core::HealthFlaw::Interrupted: return "прерван";
        case core::HealthFlaw::FewResponses: return "мало ответов";
        case core::HealthFlaw::ManyFalseStarts: return "много фальстартов";
        case core::HealthFlaw::SlowFrames: return "кадры не успевали";
        case core::HealthFlaw::NoRawTime: return "время щелчков не из сырого ввода";
        case core::HealthFlaw::FocusLost: return "окно теряло фокус";
        case core::HealthFlaw::Resized: return "окно меняло размер";
    }
    return "";
}

std::string_view part_text(core::DayPart p) {
    switch (p) {
        case core::DayPart::Morning: return "утро";
        case core::DayPart::Day: return "день";
        case core::DayPart::Evening: return "вечер";
    }
    return "";
}

// z недели — словами, с теми же порогами (D-88).
std::string_view week_text(double z) {
    if (z >= core::kHealthMuchWorse) return "заметно хуже обычного";
    if (z >= core::kHealthWorse) return "хуже обычного";
    if (z <= -core::kHealthMuchWorse) return "заметно лучше обычного";
    if (z <= -core::kHealthWorse) return "лучше обычного";
    return "как обычно";
}

// Оценка последней сессии: вердикт или почему его нет.
int render_health_report(Canvas& c, const core::Theme& th, const core::Menu& menu, int x1, int y,
                         int x2) {
    const std::vector<core::HealthSession>& sessions = menu.health_sessions();
    const core::HealthReport& r = menu.health_report();
    if (sessions.empty()) {
        y = paragraph(c, x1, y, x2, core::tr("Замеров здоровья в этой серии ещё нет"), kTitleBold,
                      th.text);
        return paragraph(
            c, x1, y, x2,
            core::trf("Первые {} — привыкание, норма — с {} замеров на {} разных "
                      "днях, своя у утра, дня и вечера.",
                      core::kHealthHabituation, core::kHealthNormMin, core::kHealthNormDays),
            kText, th.text_dim);
    }
    const core::HealthSession& last = sessions.back();
    const core::HealthAssessment& a = r.sessions.back();
    std::string head;
    if (!a.flaws.empty()) {
        std::string why;
        for (const core::HealthFlaw f : a.flaws)
            why += std::string(why.empty() ? "" : ", ") + std::string(core::tr(flaw_text(f)));
        head = core::trf("Не оценён: {}", why);
    } else if (a.habituation) {
        head = core::tr("Привыкание к замеру — в норму не идёт");
    } else if (a.verdict == core::HealthVerdict::NoVerdict) {
        head = core::trf("Норма копится: ещё {} замеров в это время суток", a.norm_missing);
    } else {
        head = core::tr(verdict_text(a.verdict));
    }
    const core::Rgba head_color =
        a.verdict == core::HealthVerdict::Worse || a.verdict == core::HealthVerdict::MuchWorse
            ? th.warn
            : th.text;
    y = paragraph(c, x1, y, x2, head, kTitleBold, head_color);
    const core::LocalTime& w = last.when;
    y = paragraph(c, x1, y, x2,
                  core::trf("Последний замер: {:02}.{:02} {:02}:{:02} · {}", w.day, w.month, w.hour,
                            w.minute, core::tr(part_text(a.part))),
                  kText, th.text_dim);
    for (const core::HealthNote n : a.notes)
        y = paragraph(c, x1, y, x2, core::tr(note_text(n)), kText, th.text);
    for (const core::HealthCause cause : a.causes)
        y = paragraph(c, x1, y, x2, core::tr(cause_text(cause)), kText, th.text);
    // Меры против нормы.
    const core::HealthMeasures& m = a.measures;
    if (m.responses == 0) {
        // Ответов нет — мер нет.
    } else if (a.norm.kind != core::NormKind::None) {
        y = paragraph(c, x1, y, x2,
                      core::trf("Медиана: {:.0f} мс · норма {:.0f} мс ({} замеров)", m.median_ms,
                                a.norm.median_ms, a.norm.sessions),
                      kText, th.text);
        y = paragraph(c, x1, y, x2,
                      core::trf("Провалы: {} из {} · обычно {:.1f} · фальстарты: {}", m.lapses,
                                m.stimuli, a.norm.lapse_rate * m.stimuli, m.false_starts),
                      kText, th.text);
    } else {
        y = paragraph(c, x1, y, x2,
                      core::trf("Медиана: {:.0f} мс · провалы: {} из {} · фальстарты: {}",
                                m.median_ms, m.lapses, m.stimuli, m.false_starts),
                      kText, th.text);
    }
    y = paragraph(c, x1, y, x2,
                  r.week_z ? core::trf("За неделю: {}", core::tr(week_text(*r.week_z)))
                           : std::string(core::tr("За неделю оценённых замеров нет")),
                  kText, th.text);
    std::string trend;
    if (!r.trend) {
        trend = core::trf("Тренд — от {} годных замеров за {} дней", core::kTrendSessions,
                          core::kTrendDays);
    } else if (r.trend->speed.contains_zero()) {
        trend = core::trf("За {} дней устойчивого изменения не видно", r.trend->days);
    } else {
        trend =
            core::trf("За {} дней медиана менялась на {:+.1f} мс в месяц (95 % ДИ {:+.1f}…{:+.1f})",
                      r.trend->days, r.trend->median_ms.per_month, r.trend->median_ms.low,
                      r.trend->median_ms.high);
    }
    y = paragraph(c, x1, y, x2, trend, kText, th.text);
    if (r.doctor)
        y = paragraph(c, x1, y, x2,
                      core::tr("Несколько замеров подряд хуже вашей нормы. Если это не "
                               "объясняется сном, временем суток, нагрузкой или простудой и вы "
                               "замечаете изменения самочувствия — это повод обсудить с врачом."),
                      kText, th.warn);
    return y;
}

}  // namespace

void render_health(Canvas& c, const core::Theme& th, const core::Profile& profile,
                   const core::Menu& menu) {
    const Rect p = core::health_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 10, "Здоровье");
    const Rect left = core::health_report_area();
    const Rect right = core::health_controls_area();
    // Пометка (М10) — внизу слева, всегда.
    const std::string_view note = core::tr(
        "Не медицинский диагноз. Оценка сравнивает ваши замеры с вашей же нормой на этом "
        "компьютере и в этих настройках. Скорость реакции зависит от сна, времени суток, "
        "усталости, кофеина, болезни и оборудования; это не измерение «скорости нейронов».");
    const int note_h = c.text_lines(note, kText, left.x2 - left.x1) * c.line_height(kText);
    c.text_left(left.x1, left.y2 - note_h, left.x2, left.y2, note, kText, th.text_dim);
    render_health_report(c, th, menu, left.x1, left.y1, left.x2);

    // Вкладки протокола и «Начать замер».
    const bool long_tab = menu.health_protocol() == core::HealthProtocol::Long;
    for (int tab = 0; tab < 2; ++tab) {
        const Rect r = core::health_tab(tab);
        const bool on = long_tab == (tab == 1);
        c.fill_round_rect(r, 6, 6, on ? th.control : th.row);
        c.text_centered(r, core::tr(tab == 0 ? "3 минуты" : "10 минут"), kText,
                        on ? th.text : th.text_dim);
    }
    const Rect start = core::health_start();
    c.fill_round_rect(start, 8, 8, th.good);
    c.text_centered(start, core::tr("Начать замер"), kTextBold, th.button_text);
    const Rect survey = core::health_survey_toggle();
    c.fill_round_rect(survey, 6, 6, th.row);
    c.pair_centered(survey,
                    core::tr(profile.settings.health_survey ? "Опрос перед замером: ON"
                                                            : "Опрос перед замером: OFF"),
                    kText, th.label, th.text);
    // Серия (D-88): новая — по кнопке; ключ оборудования сменился — подсказка.
    const int series = profile.settings.health_series;
    const std::vector<core::HealthSession>& sessions = menu.health_sessions();
    const auto valid =
        std::count_if(menu.health_report().sessions.begin(), menu.health_report().sessions.end(),
                      [](const core::HealthAssessment& a) { return a.flaws.empty(); });
    c.text_left(right.x1, right.y1 + 106, right.x2, right.y1 + 148,
                core::trf("Серия {} · замеров {}, годных {}", series, sessions.size(), valid),
                kText, th.text_dim);
    const Rect fresh = core::health_new_series();
    c.fill_round_rect(fresh, 6, 6, th.control);
    c.text_centered(fresh, core::tr("Новая серия"), kText, th.text);
    if (menu.health_key_changed())
        c.text_left(right.x1, right.y1 + 180, right.x2, right.y1 + 244,
                    core::tr("Оборудование или настройки сменились: для честного сравнения "
                             "начните новую серию — норма начнётся заново."),
                    kText, th.warn);
    // Год рождения и справка о возрасте (D-88, М11): по желанию.
    const int birth = profile.settings.birth_year;
    c.text_left(right.x1, right.y1 + 244, right.x2, right.y1 + 268,
                birth > 0 ? core::trf("Год рождения: {}", birth)
                          : std::string(core::tr("Год рождения: не указан")),
                kText, th.text);
    constexpr std::array<std::string_view, core::kBirthButtons> kBirth{"−10", "−1", "+1", "+10",
                                                                       "×"};
    for (int i = 0; i < core::kBirthButtons; ++i) {
        const Rect b = core::health_birth(i);
        c.fill_round_rect(b, 6, 6, th.button);
        c.text_centered(b, kBirth.at(static_cast<std::size_t>(i)), kText, th.button_text);
    }
    if (birth > 0)
        c.text_left(right.x1, right.y1 + 302, right.x2, right.y2,
                    core::trf("Справка: у взрослых простая реакция — около 213 мс и медленнее на "
                              "0,5 мс в год; вам около {} лет. В замере есть и задержка "
                              "компьютера (5–40 мс) — прямо сравнивать нельзя.",
                              std::max(0, menu.today().year - birth)),
                    kText, th.text_dim);
    panel_footer(c, th, p, "Esc или клик вне панели — в меню");
}

void render_survey(Canvas& c, const core::Theme& th, const core::Menu& menu) {
    const Rect p = core::survey_panel();
    panel_back(c, th, p);
    panel_title(c, th, p, 12, "Перед замером");
    const core::HealthSurvey& q = menu.survey();
    const auto yes_no = [](bool v) { return std::string(core::tr(v ? "да" : "нет")); };
    const std::array<std::string, core::kSurveyRows> rows{
        q.sleep_hours ? core::trf("Сон прошлой ночью: {:.1f} ч", *q.sleep_hours)
                      : std::string(core::tr("Сон прошлой ночью: не указан")),
        q.sleepiness ? core::trf("Сонливость 1–9 (9 — засыпаю): {}", *q.sleepiness)
                     : std::string(core::tr("Сонливость 1–9 (9 — засыпаю): не указана")),
        core::trf("Кофеин за последние 3 часа: {}", yes_no(q.caffeine)),
        core::trf("Алкоголь за последние сутки: {}", yes_no(q.alcohol)),
        core::trf("Нездоровится: {}", yes_no(q.unwell)),
    };
    for (int i = 0; i < core::kSurveyRows; ++i) {
        const Rect r = core::survey_row(i);
        c.fill_round_rect(r, 6, 6, th.row);
        c.text_left(r.x1 + 10, r.y1 + 5, r.x2 - (i < 2 ? 80 : 10), r.y2,
                    rows.at(static_cast<std::size_t>(i)), kText, th.text);
        if (i < 2) steppers(c, th, core::survey_minus(i), core::survey_plus(i));
    }
    const Rect go = core::survey_button(0);
    const Rect skip = core::survey_button(1);
    c.fill_round_rect(go, 8, 8, th.good);
    c.text_centered(go, core::tr("Начать"), kTextBold, th.button_text);
    c.fill_round_rect(skip, 8, 8, th.control);
    c.text_centered(skip, core::tr("Пропустить"), kText, th.text);
    const Rect last = core::survey_row(core::kSurveyRows - 1);
    c.text_centered(p.x1, last.y2 + 4, p.x2, go.y1 - 4,
                    core::tr("Ответы остаются только на этом компьютере"), kText, th.text_dim);
    panel_footer(c, th, p, "Esc — назад");
}

void render_series_plate(Canvas& c, const core::Theme& th) {
    constexpr int kHalfW = 280;
    constexpr int kHalfH = 62;
    const Rect plate{kW / 2 - kHalfW, kH / 2 - kHalfH, kW / 2 + kHalfW, kH / 2 + kHalfH};
    panel_back(c, th, plate);
    c.text_centered(plate.x1 + 12, plate.y1 + 14, plate.x2 - 12, plate.y1 + 46,
                    core::tr("Начать новую серию?"), kTitle, th.text);
    c.text_centered(plate.x1 + 12, plate.y1 + 50, plate.x2 - 12, plate.y1 + 92,
                    core::tr("Норма начнётся заново: с прежней новые замеры сравнивать не будут."),
                    kText, th.text_dim);
    panel_footer(c, th, plate, "Enter — новая серия · Esc — оставить");
}

void render_delete(Canvas& c, const core::Theme& th, std::string_view name,
                   const core::ScenarioReplays& replays) {
    constexpr int kHalfW = 260;
    // Строка реплеев — только когда они есть.
    const int half_h = replays.total() > 0 ? 62 : 52;
    const Rect plate{kW / 2 - kHalfW, kH / 2 - half_h, kW / 2 + kHalfW, kH / 2 + half_h};
    panel_back(c, th, plate);
    // Имя — как ввёл игрок, длинное — с «…» внутри кавычек.
    const int room =
        plate.x2 - plate.x1 - 24 - c.text_width(core::trf("Удалить сценарий «{}»?", ""), kTitle);
    c.text_centered(plate.x1 + 12, plate.y1 + 18, plate.x2 - 12, plate.y1 + 52,
                    core::trf("Удалить сценарий «{}»?", fit_text(c, name, room, kTitle)), kTitle,
                    th.text);
    // Реплеи уходят вместе со сценарием (D-87): сколько и сколько избранных.
    if (replays.total() > 0)
        c.text_centered(
            plate.x1 + 12, plate.y1 + 56, plate.x2 - 12, plate.y1 + 78,
            core::trf("И его реплеи: {}, избранных — {}", replays.total(), replays.favorites()),
            kText, th.warn);
    panel_footer(c, th, plate, "Enter — удалить · Esc — оставить");
}

void render_tutorial(Canvas& c, const core::Theme& th, int step) {
    c.fill_round_rect(0, 0, kW, kH, 1, 1, th.dim);
    const Rect p = core::tutorial_panel();
    c.fill_round_rect(p, 14, 14, th.panel);
    const int at = std::clamp(step, 0, core::kTutorialSteps - 1);
    c.text_centered(p.x1 + 20, p.y1 + 30, p.x2 - 20, p.y1 + 130,
                    core::tr(kTutorial.at(static_cast<std::size_t>(at))), kText, th.text);
    c.text_centered(p.x1, p.y2 - 54, p.x2, p.y2 - 32,
                    std::format("{} / {}", at + 1, core::kTutorialSteps), kText, th.text_dim);
    c.text_centered(p.x1, p.y2 - 30, p.x2, p.y2 - 8,
                    core::tr(at < core::kTutorialSteps - 1 ? "Клик — далее" : "Клик — начать!"),
                    kText, th.text_dim);
}

}  // namespace aim::app
