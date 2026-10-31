#include "core/studio_lists.h"

#include <algorithm>

#include "core/catalog.h"
#include "core/lang.h"
#include "core/studio_panes.h"

namespace aim::core {

namespace {

constexpr int kRowStep = kPaneRowH + kPaneGap;

// Кнопки по порядку: по ширине подписи, не помещаются в строку —
// следующей строкой. Возвращает низ последней строки кнопок.
int flow_buttons(const Rect& content, const std::vector<std::pair<ListButton, bool>>& buttons,
                 bool armed, const Measure& measure,
                 std::vector<std::pair<ListButton, Rect>>& out) {
    const int left = content.x1 + kPanePad;
    const int right = content.x2 - kPanePad;
    int x = left;
    int y = content.y1 + kPaneGap;
    for (const auto& [b, pinned] : buttons) {
        const int w = measure(list_button_label(b, pinned, armed)) + 2 * kPanePad + 4;
        if (x > left && x + w > right) {
            x = left;
            y += kRowStep;
        }
        out.emplace_back(b, Rect{x, y, std::min(x + w, right), y + kPaneRowH});
        x += w + kPaneGap;
    }
    return y + kPaneRowH;
}

int clamp_scroll(int scroll, int total, int visible) {
    return std::clamp(scroll, 0, std::max(0, total - visible));
}

// Строки списка от top до bottom с прокруткой scroll: номер строки — по
// порядку в списке.
void list_rows(const Rect& content, int top, int bottom, int total, int scroll, ListView& v) {
    const Rect area{content.x1, top, content.x2, bottom};
    const int visible = fitting_rows(area, top);
    v.total = total;
    v.all = total;
    v.scroll = clamp_scroll(scroll, total, visible);
    for (int i = 0; i < visible && v.scroll + i < total; ++i)
        v.rows.push_back({.item = v.scroll + i, .rect = pane_row(area, top, i).box});
}

// Записи каталога, подходящие фильтру f (D-102, D-105), по порядку.
std::vector<int> fitting_entries(const Studio& studio, const ListFilter& f) {
    std::vector<int> out;
    const std::vector<Scenario>& presets = studio.profile().presets;
    for (int i = 0; i < static_cast<int>(presets.size()); ++i)
        if (fits_filter(presets.at(static_cast<std::size_t>(i)), f)) out.push_back(i);
    return out;
}

}  // namespace

std::string_view list_button_label(ListButton b, bool pinned, bool armed) {
    switch (b) {
        case ListButton::Open: return tr("Открыть");
        case ListButton::New: return tr("Новый");
        case ListButton::Load: return tr("Загрузить");
        case ListButton::Pin:
        case ListButton::PinPreset: return pinned ? tr("Открепить") : tr("Закрепить");
        case ListButton::Export: return tr("Экспорт");
        case ListButton::Delete: return armed ? tr("Точно удалить?") : tr("Удалить");
        case ListButton::Copy: return tr("Копировать к себе");
    }
    return {};
}

void StudioLists::sync(const Studio& studio) {
    const Profile& p = studio.profile();
    if (selected_ <= 0 || find_scenario(p, selected_) == nullptr) {
        const Scenario* tab = studio.scenario();
        selected_ = tab != nullptr ? tab->id : p.scenarios.empty() ? 0 : p.scenarios.front().id;
    }
    entry_ = std::clamp(entry_, 0, kCatalogSize - 1);
}

void StudioLists::reset() {
    selected_ = 0;
    armed_ = false;
    scroll_own_ = 0;
    scroll_presets_ = 0;
    filter_ = {};
}

ListFilter StudioLists::presets_filter(const Studio& studio) const {
    return live_filter(studio.profile().presets, filter_);
}

void StudioLists::show_entry(int entry) {
    entry_ = std::clamp(entry, 0, kCatalogSize - 1);
    scroll_presets_ = entry_;
}

ListView StudioLists::scenarios_view(const Rect& content, const Studio& studio,
                                     const Measure& measure) const {
    ListView v;
    const Profile& p = studio.profile();
    const bool pinned = selected_ > 0 && is_pinned(p, selected_);
    const int top = flow_buttons(content,
                                 {{ListButton::Open, false},
                                  {ListButton::New, false},
                                  {ListButton::Load, false},
                                  {ListButton::Pin, pinned},
                                  {ListButton::Export, false},
                                  {ListButton::Delete, false}},
                                 armed_, measure, v.buttons) +
                    kPaneGap;
    list_rows(content, top, content.y2, static_cast<int>(p.scenarios.size()), scroll_own_, v);
    return v;
}

ListView StudioLists::presets_view(const Rect& content, const Studio& studio,
                                   const Measure& measure) const {
    ListView v;
    const bool pinned = is_pinned(studio.profile(), preset_id(entry_));
    int top = flow_buttons(content, {{ListButton::Copy, false}, {ListButton::PinPreset, pinned}},
                           false, measure, v.buttons) +
              kPaneGap;
    // Фильтр — строкой над списком (D-102, D-105).
    v.filter = {content.x1 + kPanePad, top, content.x2 - kPanePad, top + kPaneRowH};
    top += kRowStep;
    // Описание выбранной — внизу, если под ним остаются хотя бы две строки
    // списка.
    const int description = kDescriptionRows * kRowStep - kPaneGap;
    int bottom = content.y2;
    if (content.y2 - top >= description + 2 * kRowStep + kPaneGap) {
        v.description = {content.x1 + kPanePad, content.y2 - kPaneGap - description,
                         content.x2 - kPanePad, content.y2 - kPaneGap};
        bottom = v.description.y1 - kPaneGap;
    }
    const std::vector<int> entries = fitting_entries(studio, presets_filter(studio));
    list_rows(content, top, bottom, static_cast<int>(entries.size()), scroll_presets_, v);
    for (ListRow& row : v.rows)
        row.item = entries.at(static_cast<std::size_t>(row.item));
    v.all = static_cast<int>(studio.profile().presets.size());
    return v;
}

ListAction StudioLists::click(DockWindow w, Studio& studio, Vec2 p, const Rect& content,
                              const Measure& measure) {
    sync(studio);
    ListAction action = ListAction::None;
    switch (w) {
        case DockWindow::Scenarios: action = click_scenarios(studio, p, content, measure); break;
        case DockWindow::Presets: click_presets(studio, p, content, measure); break;
        case DockWindow::Options:
        case DockWindow::Stages:
        case DockWindow::About:
        case DockWindow::Code:
        case DockWindow::Preview:
        case DockWindow::Ai: break;
    }
    sync(studio);
    return action;
}

ListAction StudioLists::click_scenarios(Studio& studio, Vec2 p, const Rect& content,
                                        const Measure& measure) {
    const ListView v = scenarios_view(content, studio, measure);
    // Удаление ждёт второго щелчка — по той же кнопке, сразу.
    const bool armed = armed_;
    armed_ = false;
    for (const auto& [button, rect] : v.buttons) {
        if (!rect.contains(p)) continue;
        switch (button) {
            case ListButton::Open:
                if (selected_ > 0) studio.open(selected_);
                return ListAction::None;
            case ListButton::New: return ListAction::Wizard;
            case ListButton::Load: return ListAction::Import;
            case ListButton::Pin:
                if (selected_ > 0) studio.pin(selected_, !is_pinned(studio.profile(), selected_));
                return ListAction::None;
            case ListButton::Export: return selected_ > 0 ? ListAction::Export : ListAction::None;
            case ListButton::Delete:
                if (selected_ <= 0) return ListAction::None;
                if (armed) {
                    studio.remove(selected_);
                    selected_ = 0;
                } else {
                    armed_ = true;
                }
                return ListAction::None;
            case ListButton::Copy:
            case ListButton::PinPreset: return ListAction::None;
        }
    }
    // Щелчок выбирает, щелчок по выбранному — открывает вкладкой (D-70).
    const std::vector<Scenario>& own = studio.profile().scenarios;
    for (const ListRow& row : v.rows) {
        if (!row.rect.contains(p)) continue;
        const int id = own.at(static_cast<std::size_t>(row.item)).id;
        if (id == selected_)
            studio.open(id);
        else
            selected_ = id;
        return ListAction::None;
    }
    return ListAction::None;
}

void StudioLists::click_presets(Studio& studio, Vec2 p, const Rect& content,
                                const Measure& measure) {
    const ListView v = presets_view(content, studio, measure);
    // Фильтр — следующий по кругу, список — с начала; выбранная запись —
    // та же, хоть и скрыта.
    if (v.filter.contains(p)) {
        filter_ = next_filter(studio.profile().presets, presets_filter(studio));
        scroll_presets_ = 0;
        return;
    }
    for (const auto& [button, rect] : v.buttons) {
        if (!rect.contains(p)) continue;
        if (button == ListButton::Copy) studio.copy(entry_);
        if (button == ListButton::PinPreset) {
            const int id = preset_id(entry_);
            studio.pin(id, !is_pinned(studio.profile(), id));
        }
        return;
    }
    for (const ListRow& row : v.rows) {
        if (row.rect.contains(p)) {
            entry_ = row.item;
            return;
        }
    }
}

void StudioLists::wheel(DockWindow w, const Studio& studio, int notches, const Rect& content,
                        const Measure& measure) {
    if (w == DockWindow::Scenarios) {
        const ListView v = scenarios_view(content, studio, measure);
        scroll_own_ = clamp_scroll(v.scroll - notches, v.total, static_cast<int>(v.rows.size()));
    } else if (w == DockWindow::Presets) {
        const ListView v = presets_view(content, studio, measure);
        scroll_presets_ =
            clamp_scroll(v.scroll - notches, v.total, static_cast<int>(v.rows.size()));
    }
}

}  // namespace aim::core
