#include "core/layout.h"

#include <algorithm>

#include "core/help.h"
#include "core/measure.h"
#include "core/rounding.h"
#include "core/scenarios.h"
#include "core/wizard.h"

namespace aim::core {

double menu_row_entry(int i, Nanoseconds since_enter) {
    return std::clamp((to_ms(since_enter) - i * 80.0) / 400.0, 0.0, 1.0);
}

Rect menu_row(int i, Nanoseconds since_enter) {
    const int offset = round_half_even((1 - menu_row_entry(i, since_enter)) * 20);
    const int y = kButtonsY + i * (kButtonH + kButtonGap) + offset;
    return {kButtonsX, y, kButtonsX + kButtonW, y + kButtonH};
}

Rect menu_row_edit(int i, Nanoseconds since_enter) {
    const Rect r = menu_row(i, since_enter);
    return {r.x2 - 28, r.y1, r.x2, r.y2};
}

Rect menu_row_page(int i, Nanoseconds since_enter) {
    const Rect r = menu_row(i, since_enter);
    return {r.x2 - 56, r.y1, r.x2 - 28, r.y2};
}

Rect plate_record() {
    // Между превью (до kPlate.y2 − 58) и «Кликни для старта».
    return {kPlate.x1 + 30, kPlate.y2 - 54, kPlate.x2 - 30, kPlate.y2 - 32};
}

Rect menu_track() {
    const int y2 = kButtonsY + kMenuRows * (kButtonH + kButtonGap) - kButtonGap;
    return {kButtonsX + kButtonW + 3, kButtonsY, kButtonsX + kButtonW + 9, y2};
}

Rect mini_button(MiniButton b) {
    const int x = 10 + static_cast<int>(b) * 100;
    return {x, kH - 35, x + 90, kH - 10};
}

Rect result_button(ResultButton b, bool with_replay, bool with_next) {
    if (b == ResultButton::Next && !with_next) return {};
    constexpr int kColumnCenter = (kResultMeasuresX1 + kResultMeasuresX2) / 2;
    const int count = (with_next ? 1 : 0) + 2 + (with_replay ? 1 : 0);
    // Четыре обычной ширины шире столбца мер, а слева под ним — карта
    // промахов: кнопки уже.
    const int w = count > 3 ? kResultButtonNarrowW : kResultButtonW;
    const int total = count * w + (count - 1) * kResultButtonGap;
    const int index = static_cast<int>(b) - (with_next ? 0 : 1);
    const int x = kColumnCenter - total / 2 + index * (w + kResultButtonGap);
    return {x, kResultButtonsY, x + w, kResultButtonsY + kResultButtonH};
}

Rect settings_panel() {
    const int x = (kW - kSettingsW) / 2;
    const int y = (kH - kSettingsH) / 2;
    return {x, y, x + kSettingsW, y + kSettingsH};
}

int settings_row_y(int row) {
    return settings_panel().y1 + 58 + row * kSettingsRowH;
}

Rect settings_minus(int row) {
    const int x = settings_panel().x1 + kSettingsW - 2 * kSettingsButton - 56;
    const int y = settings_row_y(row);
    return {x, y, x + kSettingsButton, y + kSettingsButton};
}

Rect settings_plus(int row) {
    const int x = settings_panel().x1 + kSettingsW - kSettingsButton - 16;
    const int y = settings_row_y(row);
    return {x, y, x + kSettingsButton, y + kSettingsButton};
}

Rect settings_toggle(int row) {
    const Rect p = settings_panel();
    const int y = settings_row_y(row);
    return {p.x1 + 20, y, p.x2 - 20, y + kSettingsButton};
}

Rect settings_reset() {
    const int x = settings_panel().x1 + (kSettingsW - 180) / 2;
    const int y = settings_row_y(kSettingsResetRow) + 4;
    return {x, y, x + 180, y + 32};
}

Rect settings_theme_edit() {
    const Rect t = settings_toggle(kSettingsThemeRow);
    return {t.x2 - 120, t.y1, t.x2, t.y2};
}

Rect settings_theme_cycle() {
    const Rect t = settings_toggle(kSettingsThemeRow);
    return {t.x1, t.y1, settings_theme_edit().x1 - 8, t.y2};
}

Rect settings_hardware_calibrate() {
    const Rect t = settings_toggle(kSettingsHardwareRow);
    return {t.x2 - 120, t.y1, t.x2, t.y2};
}

Rect settings_import() {
    const Rect t = settings_toggle(kSettingsBuiltinsRow);
    return {t.x2 - 120, t.y1, t.x2, t.y2};
}

Rect settings_builtins() {
    const Rect t = settings_toggle(kSettingsBuiltinsRow);
    return {t.x1, t.y1, settings_import().x1 - 8, t.y2};
}

Rect settings_hardware_cycle() {
    const Rect t = settings_toggle(kSettingsHardwareRow);
    return {t.x1, t.y1, settings_hardware_calibrate().x1 - 8, t.y2};
}

Rect calibration_panel() {
    const int x = (kW - kCalibrationW) / 2;
    const int y = (kH - kCalibrationH) / 2;
    return {x, y, x + kCalibrationW, y + kCalibrationH};
}

Rect calibration_tab(int i) {
    const Rect p = calibration_panel();
    constexpr int kTab = 200;
    constexpr int kGap = 12;
    const int x = p.x1 +
                  (kCalibrationW - kCalibrationTabs * kTab - (kCalibrationTabs - 1) * kGap) / 2 +
                  i * (kTab + kGap);
    return {x, p.y1 + 46, x + kTab, p.y1 + 74};
}

Rect calibration_name() {
    const Rect p = calibration_panel();
    return {p.x1 + 16, p.y1 + 82, p.x2 - 16, p.y1 + 110};
}

Rect calibration_row(int i) {
    const Rect p = calibration_panel();
    // Строка, под ней — подсказка, затем следующая строка.
    const int y = p.y1 + 124 + i * (36 + kCalibrationHintLines * kCalibrationHintH + 12);
    return {p.x1 + 16, y, p.x2 - 16, y + 30};
}

int shoot_hint_y() {
    return calibration_panel().y1 + 118;
}

Rect calibration_shoot_button() {
    const Rect p = calibration_panel();
    constexpr int kButton = 240;
    const int x = p.x1 + (kCalibrationW - kButton) / 2;
    const int y = shoot_hint_y() + kShootHintLines * kCalibrationHintH + 6;
    return {x, y, x + kButton, y + 30};
}

Rect calibration_shot(int i) {
    const Rect p = calibration_panel();
    constexpr int kPerColumn = 5;
    constexpr int kGap = 16;
    constexpr int kShotW = (kCalibrationW - 32 - kGap) / 2;
    const int x = p.x1 + 16 + (i / kPerColumn) * (kShotW + kGap);
    const int y = calibration_shoot_button().y2 + 10 + (i % kPerColumn) * 28;
    return {x, y, x + kShotW, y + 26};
}

Rect calibration_shot_minus(int i) {
    const Rect r = calibration_shot(i);
    return {r.x2 - 2 * kSettingsButton - 8, r.y1 + 1, r.x2 - kSettingsButton - 8, r.y2 - 1};
}

Rect calibration_shot_plus(int i) {
    const Rect r = calibration_shot(i);
    return {r.x2 - kSettingsButton - 2, r.y1 + 1, r.x2 - 2, r.y2 - 1};
}

int calibration_result_y() {
    return calibration_shot(4).y2 + 8;
}

int sensor_result_y() {
    return calibration_shoot_button().y2 + 10;
}

Rect sensor_mouse_row() {
    const Rect p = calibration_panel();
    const int y = sensor_result_y() + 32;
    return {p.x1 + 16, y, p.x2 - 16, y + 30};
}

Rect sensor_mouse_minus() {
    const Rect r = sensor_mouse_row();
    return {r.x2 - 2 * kSettingsButton - 70, r.y1 + 1, r.x2 - kSettingsButton - 70, r.y2 - 1};
}

Rect sensor_mouse_plus() {
    const Rect r = sensor_mouse_row();
    return {r.x2 - kSettingsButton - 4, r.y1 + 1, r.x2 - 4, r.y2 - 1};
}

Rect calibration_minus(int i) {
    const Rect r = calibration_row(i);
    return {r.x2 - 2 * kSettingsButton - 70, r.y1 + 1, r.x2 - kSettingsButton - 70, r.y2 - 1};
}

Rect calibration_plus(int i) {
    const Rect r = calibration_row(i);
    return {r.x2 - kSettingsButton - 4, r.y1 + 1, r.x2 - 4, r.y2 - 1};
}

int calibration_hint_y(int i) {
    return calibration_row(i).y2 + 6;
}

Rect calibration_button(CalibrationButton b) {
    const Rect p = calibration_panel();
    constexpr int kButton = 200;
    constexpr int kGap = 24;
    const int x =
        p.x1 + (kCalibrationW - 2 * kButton - kGap) / 2 + static_cast<int>(b) * (kButton + kGap);
    const int y = p.y2 - 82;
    return {x, y, x + kButton, y + 34};
}

Rect help_panel() {
    const int x = (kW - kHelpW) / 2;
    const int y = (kH - kHelpH) / 2;
    return {x, y, x + kHelpW, y + kHelpH};
}

Rect help_track() {
    const Rect p = help_panel();
    const int top = p.y1 + kHelpTop;
    return {p.x2 - 22, top, p.x2 - 12, top + kHelpVisibleLines * kHelpLineH};
}

Rect constructor_panel() {
    const int x = (kW - kConstructorW) / 2;
    const int y = (kH - kConstructorH) / 2;
    return {x, y, x + kConstructorW, y + kConstructorH};
}

namespace {

// Справа от имени — «Конструктор» (editor_studio) и вкладка «О сценарии»
// (editor_view_tab).
constexpr int kAboutTabW = 120;
constexpr int kStudioButtonW = 110;

}  // namespace

Rect editor_name() {
    const Rect p = constructor_panel();
    return {p.x1 + 16, p.y1 + 12, p.x2 - 16 - kAboutTabW - 8 - kStudioButtonW - 8, p.y1 + 40};
}

Rect editor_studio() {
    const Rect name = editor_name();
    return {name.x2 + 8, name.y1, name.x2 + 8 + kStudioButtonW, name.y2};
}

namespace {

// Строки опций — под строкой заготовок (D-92) и вкладками этапов (D-97).
constexpr int kPresetsTop = 48;
constexpr int kPresetsH = 28;
constexpr int kPresetsW = 312;
constexpr int kTabsTop = kPresetsTop + kPresetsH + 4;
constexpr int kTabW = 24;
constexpr int kTabStep = 28;
constexpr int kStageLabelW = 52;
constexpr int kVariantLabelW = 76;
constexpr int kVariantsGap = 20;
constexpr int kViewTabW = 104;  // три вида: «Опции», «Переход», «Нейросеть»
constexpr int kViewTabGap = 8;
constexpr int kOptionsTop = kTabsTop + kPresetsH + 10;
// Список заготовок: пункт — шаг kPresetItemH, ширина kPresetsListW.
constexpr int kPresetItemH = 26;
constexpr int kPresetsListW = 300;

}  // namespace

Rect constructor_presets() {
    const Rect p = constructor_panel();
    return {p.x1 + 16, p.y1 + kPresetsTop, p.x1 + 16 + kPresetsW, p.y1 + kPresetsTop + kPresetsH};
}

Rect editor_view_tab(int tab) {
    const Rect p = constructor_panel();
    // «О сценарии» (D-102) — справа от имени: о нём и речь.
    if (tab == kAboutTab) {
        const Rect studio = editor_studio();
        return {studio.x2 + kViewTabGap, studio.y1, p.x2 - 16, studio.y2};
    }
    const int x2 = p.x2 - 16 - (2 - tab) * (kViewTabW + kViewTabGap);
    return {x2 - kViewTabW, p.y1 + kPresetsTop, x2, p.y1 + kPresetsTop + kPresetsH};
}

Rect editor_stage_label() {
    const Rect p = constructor_panel();
    return {p.x1 + 16, p.y1 + kTabsTop, p.x1 + 16 + kStageLabelW, p.y1 + kTabsTop + kPresetsH};
}

Rect editor_stage_tab(int i) {
    const Rect label = editor_stage_label();
    const int x = label.x2 + i * kTabStep;
    return {x, label.y1, x + kTabW, label.y2};
}

Rect editor_variant_label() {
    const int x = editor_stage_tab(kMaxStages).x2 + kVariantsGap;
    const Rect stage = editor_stage_label();
    return {x, stage.y1, x + kVariantLabelW, stage.y2};
}

Rect editor_variant_tab(int i) {
    const Rect label = editor_variant_label();
    const int x = label.x2 + i * kTabStep;
    return {x, label.y1, x + kTabW, label.y2};
}

Rect constructor_presets_list() {
    const Rect line = constructor_presets();
    return {line.x1, line.y2 + 2, line.x1 + kPresetsListW,
            line.y2 + 2 + 8 + kPresetCount * kPresetItemH};
}

Rect constructor_preset_item(int i) {
    const Rect list = constructor_presets_list();
    const int y = list.y1 + 4 + i * kPresetItemH;
    return {list.x1 + 4, y, list.x2 - 4, y + kPresetItemH - 2};
}

Rect constructor_row(int row) {
    const Rect p = constructor_panel();
    const int y = p.y1 + kOptionsTop + row * kConstructorRowH;
    return {p.x1 + 16, y, p.x2 - 16, y + kConstructorRowH - 4};
}

Rect constructor_minus(int row) {
    const Rect r = constructor_row(row);
    return {r.x2 - 150, r.y1, r.x2 - 122, r.y2};
}

Rect constructor_plus(int row) {
    const Rect r = constructor_row(row);
    return {r.x2 - 28, r.y1, r.x2, r.y2};
}

Rect editor_button(EditorButton b) {
    const Rect p = constructor_panel();
    constexpr int kGap = 16;
    constexpr int kButton = (kConstructorW - 32 - 3 * kGap) / 4;
    const int x = p.x1 + 16 + static_cast<int>(b) * (kButton + kGap);
    const int y = p.y1 + kOptionsTop + kShownRowsMax * kConstructorRowH + 6;
    return {x, y, x + kButton, y + 34};
}

Rect about_row(AboutRow row) {
    // Описание — четыре строки опций: до kMaxDescription знаков с
    // переносом и широким шрифтом.
    if (row == AboutRow::Description) {
        const Rect first = constructor_row(0);
        return {first.x1, first.y1, first.x2, constructor_row(3).y2};
    }
    return constructor_row(static_cast<int>(row) + 3);
}

namespace {

// Мастер (D-101): вопрос — во всю ширину; под ним слева плитки и
// пояснение, справа — предпросмотр; строки — во всю ширину ниже.
constexpr int kWizardTabsTop = 12;
constexpr int kWizardTabH = 28;
constexpr int kWizardTabGap = 6;
constexpr int kWizardTop = 48;
constexpr int kWizardPreviewW = 272;
constexpr int kWizardPreviewH = kWizardPreviewW * kH / kW;
constexpr int kWizardLeftW = kConstructorW - 32 - kWizardPreviewW - 16;
constexpr int kWizardTileH = 44;
constexpr int kWizardTileGap = 6;
constexpr int kWizardTilesTop = kWizardTop + 42;
constexpr int kWizardRowsTop = 344;
constexpr int kWizardRowStep = 30;
constexpr int kWizardButtonsTop = 498;

}  // namespace

Rect wizard_step_tab(int step) {
    const Rect p = constructor_panel();
    constexpr int kStepTabW = (kConstructorW - 32 - 5 * kWizardTabGap) / 6;
    const int x = p.x1 + 16 + step * (kStepTabW + kWizardTabGap);
    return {x, p.y1 + kWizardTabsTop, x + kStepTabW, p.y1 + kWizardTabsTop + kWizardTabH};
}

Rect wizard_question() {
    const Rect p = constructor_panel();
    return {p.x1 + 16, p.y1 + kWizardTop, p.x2 - 16, p.y1 + kWizardTilesTop - 6};
}

Rect wizard_answer(int i) {
    const Rect p = constructor_panel();
    constexpr int kTileW = (kWizardLeftW - kWizardTileGap) / 2;
    const int x = p.x1 + 16 + (i % 2) * (kTileW + kWizardTileGap);
    const int y = p.y1 + kWizardTilesTop + (i / 2) * (kWizardTileH + kWizardTileGap);
    return {x, y, x + kTileW, y + kWizardTileH};
}

Rect wizard_hint(int answers) {
    const Rect last = wizard_answer(std::clamp(answers, 1, kMaxWizardAnswers) - 1);
    const Rect p = constructor_panel();
    return {p.x1 + 16, last.y2 + 10, p.x1 + 16 + kWizardLeftW, p.y1 + kWizardRowsTop - 6};
}

Rect wizard_preview() {
    const Rect p = constructor_panel();
    return {p.x2 - 16 - kWizardPreviewW, p.y1 + kWizardTilesTop, p.x2 - 16,
            p.y1 + kWizardTilesTop + kWizardPreviewH};
}

Rect wizard_caption() {
    const Rect v = wizard_preview();
    return {v.x1, v.y2 + 6, v.x2, constructor_panel().y1 + kWizardRowsTop - 6};
}

Rect wizard_row(int r) {
    const Rect p = constructor_panel();
    const int y = p.y1 + kWizardRowsTop + r * kWizardRowStep;
    return {p.x1 + 16, y, p.x2 - 16, y + kWizardRowStep - 4};
}

Rect wizard_minus(int r) {
    const Rect row = wizard_row(r);
    return {row.x2 - 150, row.y1, row.x2 - 122, row.y2};
}

Rect wizard_plus(int r) {
    const Rect row = wizard_row(r);
    return {row.x2 - 28, row.y1, row.x2, row.y2};
}

Rect wizard_button(WizardButton b) {
    const Rect p = constructor_panel();
    constexpr int kGap = 16;
    constexpr int kButton = (kConstructorW - 32 - 2 * kGap) / 3;
    const int x = p.x1 + 16 + static_cast<int>(b) * (kButton + kGap);
    const int y = p.y1 + kWizardButtonsTop;
    return {x, y, x + kButton, y + 34};
}

namespace {

// Каталог (D-105): слева — фильтр и список, справа — предпросмотр и что
// о выбранном; кнопки — во всю ширину, как у мастера.
constexpr int kCatalogTop = 48;
constexpr int kCatalogListW = 300;
constexpr int kCatalogFilterH = 26;
constexpr int kCatalogRowsTop = kCatalogTop + kCatalogFilterH + 8;
constexpr int kCatalogRowH = 26;
constexpr int kCatalogRowStep = 28;
constexpr int kCatalogTrackW = 6;
constexpr int kCatalogRightX = 16 + kCatalogListW + 16;
static_assert(kCatalogRowsTop + kCatalogRows * kCatalogRowStep <= kWizardButtonsTop);

}  // namespace

Rect catalog_filter_box() {
    const Rect p = constructor_panel();
    return {p.x1 + 16, p.y1 + kCatalogTop, p.x1 + 16 + kCatalogListW,
            p.y1 + kCatalogTop + kCatalogFilterH};
}

Rect catalog_row(int r) {
    const Rect p = constructor_panel();
    const int y = p.y1 + kCatalogRowsTop + r * kCatalogRowStep;
    return {p.x1 + 16, y, p.x1 + 16 + kCatalogListW - kCatalogTrackW - 6, y + kCatalogRowH};
}

Rect catalog_track() {
    const Rect first = catalog_row(0);
    const Rect last = catalog_row(kCatalogRows - 1);
    const int x2 = constructor_panel().x1 + 16 + kCatalogListW;
    return {x2 - kCatalogTrackW, first.y1, x2, last.y2};
}

Rect catalog_preview() {
    const Rect p = constructor_panel();
    const int x =
        p.x1 + kCatalogRightX + (kConstructorW - 16 - kCatalogRightX - kWizardPreviewW) / 2;
    return {x, p.y1 + kCatalogTop, x + kWizardPreviewW, p.y1 + kCatalogTop + kWizardPreviewH};
}

Rect catalog_info() {
    const Rect p = constructor_panel();
    return {p.x1 + kCatalogRightX, catalog_preview().y2 + 8, p.x2 - 16,
            p.y1 + kWizardButtonsTop - 8};
}

Rect catalog_button(CatalogButton b) {
    // Как у мастера: три кнопки в ряд.
    return wizard_button(static_cast<WizardButton>(b));
}

namespace {

// Строка row вида «Нейросеть» в месте area — как строка опций редактора;
// «−» и «+» — как у неё.
Rect ai_row(const Rect& area, int row) {
    const int y = area.y1 + row * kConstructorRowH;
    return {area.x1, y, area.x2, y + kConstructorRowH - 4};
}

Rect ai_minus(const Rect& area, int row) {
    const Rect r = ai_row(area, row);
    return {r.x2 - 150, r.y1, r.x2 - 122, r.y2};
}

Rect ai_plus(const Rect& area, int row) {
    const Rect r = ai_row(area, row);
    return {r.x2 - 28, r.y1, r.x2, r.y2};
}

}  // namespace

Rect ai_area() {
    const Rect top = constructor_row(0);
    return {top.x1, top.y1, top.x2, editor_button(EditorButton::Start).y1 - 8};
}

Rect ai_request_box(const Rect& area) {
    return {area.x1, area.y1, area.x2, area.y1 + 4 * kAiLineH + 6};
}

Rect ai_send(const Rect& area) {
    const Rect box = ai_request_box(area);
    return {box.x1, box.y2 + 8, box.x1 + 150, box.y2 + 36};
}

Rect ai_settings_open(const Rect& area) {
    const Rect box = ai_request_box(area);
    return {box.x2 - 240, box.y2 + 8, box.x2, box.y2 + 36};
}

Rect ai_settings_close(const Rect& area) {
    return ai_revert(area);
}

Rect ai_reply_area(const Rect& area) {
    const Rect send = ai_send(area);
    const Rect apply = ai_apply(area);
    return {send.x1, send.y2 + 8, ai_request_box(area).x2, apply.y1 - 6};
}

Rect ai_apply(const Rect& area) {
    return {area.x1, area.y2 - 28, area.x1 + 150, area.y2};
}

Rect ai_discard(const Rect& area) {
    const Rect apply = ai_apply(area);
    return {apply.x2 + 12, apply.y1, apply.x2 + 12 + 150, apply.y2};
}

Rect ai_revert(const Rect& area) {
    const Rect apply = ai_apply(area);
    const int x2 = ai_request_box(area).x2;
    return {x2 - 230, apply.y1, x2, apply.y2};
}

Rect ai_setting_row(AiSettingRow row, const Rect& area) {
    return ai_row(area, static_cast<int>(row));
}

Rect ai_key_clear(const Rect& area) {
    const Rect r = ai_setting_row(AiSettingRow::Key, area);
    return {r.x2 - 120, r.y1, r.x2, r.y2};
}

Rect ai_limit_minus(const Rect& area) {
    return ai_minus(area, static_cast<int>(AiSettingRow::Limit));
}

Rect ai_limit_plus(const Rect& area) {
    return ai_plus(area, static_cast<int>(AiSettingRow::Limit));
}

Rect ai_check(const Rect& area) {
    const Rect r = ai_setting_row(AiSettingRow::Check, area);
    return {r.x1, r.y1, r.x1 + 260, r.y2};
}

Rect ai_ffmpeg_check(const Rect& area) {
    const Rect r = ai_setting_row(AiSettingRow::Ffmpeg, area);
    return {r.x2 - 120, r.y1, r.x2, r.y2};
}

Rect ai_video_open(const Rect& area) {
    const Rect send = ai_send(area);
    return {send.x2 + 12, send.y1, send.x2 + 12 + 130, send.y2};
}

namespace {

// Вид записи: ряды строк опций; кадр шкалы — слева в рядах 1–4, 16:9.
constexpr int kVideoThumbRows = 4;
constexpr int kVideoThumbW = (kVideoThumbRows * kConstructorRowH - 4) * 16 / 9;

// Ряд row правой части: справа от кадра шкалы.
Rect video_right(const Rect& area, int row) {
    const Rect r = ai_row(area, row);
    return {r.x1 + kVideoThumbW + 12, r.y1, r.x2, r.y2};
}

}  // namespace

Rect ai_video_file(const Rect& area) {
    const Rect r = ai_row(area, 0);
    return {r.x1, r.y1, ai_video_pick(area).x1 - 8, r.y2};
}

Rect ai_video_pick(const Rect& area) {
    const Rect r = ai_row(area, 0);
    return {r.x2 - 150, r.y1, r.x2, r.y2};
}

Rect ai_video_thumb(const Rect& area) {
    const Rect top = ai_row(area, 1);
    return {top.x1, top.y1, top.x1 + kVideoThumbW, ai_row(area, kVideoThumbRows).y2};
}

Rect ai_video_start(const Rect& area) {
    return video_right(area, 1);
}

Rect ai_video_start_minus(const Rect& area) {
    return ai_minus(area, 1);
}

Rect ai_video_start_plus(const Rect& area) {
    return ai_plus(area, 1);
}

Rect ai_video_length(const Rect& area) {
    return video_right(area, 2);
}

Rect ai_video_length_minus(const Rect& area) {
    return ai_minus(area, 2);
}

Rect ai_video_length_plus(const Rect& area) {
    return ai_plus(area, 2);
}

Rect ai_video_frames(const Rect& area) {
    return video_right(area, 3);
}

Rect ai_video_game(const Rect& area) {
    return video_right(area, 4);
}

Rect ai_video_timeline(const Rect& area) {
    return ai_row(area, kVideoThumbRows + 1);
}

Rect ai_video_state(const Rect& area) {
    return ai_row(area, kVideoThumbRows + 2);
}

Rect ai_video_note(const Rect& area) {
    const Rect top = ai_row(area, kVideoThumbRows + 3);
    return {top.x1, top.y1, top.x2, ai_apply(area).y1 - 6};
}

Rect theme_editor_panel() {
    const int x = (kW - kEditorW) / 2;
    const int y = (kH - kEditorH) / 2;
    return {x, y, x + kEditorW, y + kEditorH};
}

Rect theme_editor_list() {
    const Rect p = theme_editor_panel();
    return {p.x1 + 16, p.y1 + 56, p.x1 + 380, p.y1 + 56 + kEditorRows * kEditorRowH};
}

Rect theme_editor_row(int visible) {
    const Rect l = theme_editor_list();
    const int y = l.y1 + visible * kEditorRowH;
    return {l.x1, y, l.x2 - 14, y + kEditorRowH - 2};
}

Rect theme_editor_track() {
    const Rect l = theme_editor_list();
    return {l.x2 - 8, l.y1, l.x2, l.y2};
}

namespace {

// Правая часть редактора: цвет выбранной роли.
constexpr int kEditorRight = 400;  // от левого края панели

}  // namespace

Rect theme_editor_sample() {
    const Rect p = theme_editor_panel();
    return {p.x1 + kEditorRight, p.y1 + 132, p.x1 + kEditorRight + 120, p.y1 + 212};
}

Rect theme_editor_label(int channel) {
    const Rect p = theme_editor_panel();
    const int y = p.y1 + 226 + channel * 50;
    return {p.x1 + kEditorRight, y, p.x2 - 16, y + 22};
}

Rect theme_editor_slider(int channel) {
    const Rect l = theme_editor_label(channel);
    return {l.x1, l.y2 + 2, l.x2, l.y2 + 22};
}

Rect theme_editor_reset() {
    const Rect p = theme_editor_panel();
    const int x = p.x1 + kEditorRight;
    return {x, p.y1 + 432, x + 200, p.y1 + 462};
}

Rect theme_editor_save() {
    const Rect p = theme_editor_panel();
    const int cx = (p.x1 + p.x2) / 2;
    return {cx - 200, p.y2 - 50, cx - 12, p.y2 - 18};
}

Rect theme_editor_cancel() {
    const Rect p = theme_editor_panel();
    const int cx = (p.x1 + p.x2) / 2;
    return {cx + 12, p.y2 - 50, cx + 200, p.y2 - 18};
}

Rect page_panel() {
    const int x = (kW - kPageW) / 2;
    const int y = (kH - kPageH) / 2;
    return {x, y, x + kPageW, y + kPageH};
}

namespace {

// Страница сверху вниз: имя и параметры; «О сценарии» — строка сведений и
// три строки описания (D-102); рекорд и среднее; подписи списков; списки.
constexpr int kPageAboutTop = 88;
constexpr int kPageAboutH = 78;
constexpr int kPageStatsTop = kPageAboutTop + kPageAboutH + 4;
constexpr int kPageListsTop = kPageStatsTop + 80;
constexpr int kPageBestStep = 26;
constexpr int kPageRunStep = 23;

}  // namespace

Rect page_about() {
    const Rect p = page_panel();
    return {p.x1 + 24, p.y1 + kPageAboutTop, p.x2 - 24, p.y1 + kPageAboutTop + kPageAboutH};
}

Rect page_stats() {
    const Rect p = page_panel();
    return {p.x1 + 24, p.y1 + kPageStatsTop, p.x2 - 216, p.y1 + kPageStatsTop + 44};
}

Rect page_replay() {
    const Rect p = page_panel();
    return {p.x2 - 200, p.y1 + kPageStatsTop + 2, p.x2 - 20, p.y1 + kPageStatsTop + 32};
}

Rect page_best_row(int i) {
    const Rect p = page_panel();
    const int y = p.y1 + kPageListsTop + i * kPageBestStep;
    return {p.x1 + 16, y, p.x1 + 256, y + kPageBestStep - 3};
}

Rect page_run_row(int i) {
    const Rect p = page_panel();
    const int y = p.y1 + kPageListsTop + i * kPageRunStep;
    return {p.x1 + 272, y, p.x2 - 24, y + kPageRunStep - 2};
}

Rect page_track() {
    const Rect first = page_run_row(0);
    const Rect last = page_run_row(kPageRows - 1);
    return {first.x2 + 3, first.y1, first.x2 + 9, last.y2};
}

Rect page_run_play(int i) {
    const Rect r = page_run_row(i);
    return {r.x2 - 50, r.y1, r.x2 - 26, r.y2};
}

Rect page_run_star(int i) {
    const Rect r = page_run_row(i);
    return {r.x2 - 24, r.y1, r.x2, r.y2};
}

Rect page_filter(int tab) {
    // «Избранные» — шире: подпись длиннее.
    const Rect first = page_run_row(0);
    const int x2 = first.x2 - (tab == 0 ? 144 : 0);
    return {x2 - (tab == 0 ? 72 : 140), first.y1 - 28, x2, first.y1 - 6};
}

Rect page_keep() {
    const Rect last = page_run_row(kPageRows - 1);
    return {last.x1, last.y2 + 8, last.x2, last.y2 + 32};
}

Rect page_keep_minus() {
    const Rect k = page_keep();
    return {k.x2 - 96, k.y1, k.x2 - 68, k.y2};
}

Rect page_keep_plus() {
    const Rect k = page_keep();
    return {k.x2 - 28, k.y1, k.x2, k.y2};
}

Rect page_set_prev() {
    const Rect p = page_panel();
    return {p.x1 + 20, p.y1 + 50, p.x1 + 52, p.y1 + 82};
}

Rect page_set_next() {
    const Rect p = page_panel();
    return {p.x2 - 52, p.y1 + 50, p.x2 - 20, p.y1 + 82};
}

Rect page_export() {
    const Rect p = page_panel();
    return {p.x2 - 126, p.y1 + 12, p.x2 - 16, p.y1 + 40};
}

Rect page_totals() {
    const Rect last = page_best_row(kPageBest - 1);
    return {last.x1, last.y2 + 10, last.x2, last.y2 + 56};
}

Rect health_panel() {
    const int x = (kW - kHealthW) / 2;
    const int y = (kH - kHealthH) / 2;
    return {x, y, x + kHealthW, y + kHealthH};
}

Rect health_report_area() {
    const Rect p = health_panel();
    return {p.x1 + 20, p.y1 + 50, p.x1 + 480, p.y2 - 34};
}

Rect health_controls_area() {
    const Rect p = health_panel();
    return {p.x1 + 500, p.y1 + 50, p.x2 - 20, p.y2 - 34};
}

Rect health_tab(int i) {
    const Rect a = health_controls_area();
    const int w = (a.x2 - a.x1 - 8) / 2;
    const int x = a.x1 + i * (w + 8);
    return {x, a.y1, x + w, a.y1 + 26};
}

Rect health_start() {
    const Rect a = health_controls_area();
    return {a.x1, a.y1 + 34, a.x2, a.y1 + 68};
}

Rect health_survey_toggle() {
    const Rect a = health_controls_area();
    return {a.x1, a.y1 + 76, a.x2, a.y1 + 102};
}

Rect health_new_series() {
    const Rect a = health_controls_area();
    return {a.x1, a.y1 + 148, a.x2, a.y1 + 174};
}

Rect health_birth(int i) {
    const Rect a = health_controls_area();
    constexpr int kGap = 5;
    const int w = (a.x2 - a.x1 - kGap * (kBirthButtons - 1)) / kBirthButtons;
    const int x = a.x1 + i * (w + kGap);
    return {x, a.y1 + 270, x + w, a.y1 + 294};
}

Rect survey_panel() {
    constexpr int kSurveyW = 560;
    constexpr int kSurveyH = 340;
    const int x = (kW - kSurveyW) / 2;
    const int y = (kH - kSurveyH) / 2;
    return {x, y, x + kSurveyW, y + kSurveyH};
}

Rect survey_row(int i) {
    const Rect p = survey_panel();
    const int y = p.y1 + 64 + i * 36;
    return {p.x1 + 20, y, p.x2 - 20, y + 28};
}

Rect survey_minus(int i) {
    const Rect r = survey_row(i);
    return {r.x2 - 70, r.y1 + 2, r.x2 - 40, r.y2 - 2};
}

Rect survey_plus(int i) {
    const Rect r = survey_row(i);
    return {r.x2 - 34, r.y1 + 2, r.x2 - 4, r.y2 - 2};
}

Rect survey_button(int i) {
    const Rect p = survey_panel();
    const int w = (p.x2 - p.x1 - 60) / 2;
    const int x = p.x1 + 20 + i * (w + 20);
    return {x, p.y2 - 74, x + w, p.y2 - 42};
}

Rect history_row(int i) {
    const Rect p = history_panel();
    const int y = p.y1 + 68 + i * 40;
    return {p.x1 + 12, y, p.x2 - 12, y + 38};
}

Rect history_track() {
    const Rect first = history_row(0);
    const Rect last = history_row(kHistoryRows - 1);
    return {first.x2 + 3, first.y1, first.x2 + 9, last.y2};
}

Rect history_panel() {
    const int x = (kW - kHistoryW) / 2;
    const int y = (kH - kHistoryH) / 2;
    return {x, y, x + kHistoryW, y + kHistoryH};
}

Rect history_tab(int i) {
    const Rect p = history_panel();
    constexpr int kTab = 220;
    constexpr int kGap = 12;
    const int x = p.x1 + (kHistoryW - 2 * kTab - kGap) / 2 + i * (kTab + kGap);
    return {x, p.y1 + 42, x + kTab, p.y1 + 64};
}

Rect history_export() {
    const Rect p = history_panel();
    return {p.x1 + 20, p.y1 + 398, p.x1 + 240, p.y1 + 428};
}

Rect achievements_panel() {
    const int x = (kW - kAchievementsW) / 2;
    const int y = (kH - kAchievementsH) / 2;
    return {x, y, x + kAchievementsW, y + kAchievementsH};
}

Rect tutorial_panel() {
    const int x = (kW - kTutorialW) / 2;
    const int y = (kH - kTutorialH) / 2;
    return {x, y, x + kTutorialW, y + kTutorialH};
}

Rect profiles_panel() {
    const int x = (kW - kProfilesW) / 2;
    const int y = (kH - kProfilesH) / 2;
    return {x, y, x + kProfilesW, y + kProfilesH};
}

Rect profile_row(int number) {
    const Rect p = profiles_panel();
    const int y = p.y1 + 60 + (number - 1) * 50;
    return {p.x1 + 20, y, p.x1 + 340, y + 40};
}

}  // namespace aim::core
