#include "core/studio_panes.h"

#include <algorithm>
#include <format>
#include <utility>

#include "core/lang.h"

namespace aim::core {

namespace {

constexpr int kRowStep = kPaneRowH + kPaneGap;
// Прокрутка окон — scroll_[…].
constexpr std::size_t kScrollOptions = 0;
constexpr std::size_t kScrollStages = 1;
constexpr std::size_t kScrollAbout = 2;
constexpr std::size_t kScrollPresets = 3;

// Строка slot окна, первая — с top: рамка во всю ширину, справа — «−»,
// значение и «+».
PaneRow pane_row(const Rect& content, int top, int slot) {
    const int y = top + slot * kRowStep;
    PaneRow r;
    r.box = {content.x1 + kPanePad, y, content.x2 - kPanePad, y + kPaneRowH};
    const int value = std::min(kPaneValue, (r.box.x2 - r.box.x1) / 3);
    r.plus = {r.box.x2 - 2 - kPaneStep, y + 2, r.box.x2 - 2, y + kPaneRowH - 2};
    r.minus = {r.plus.x1 - value - kPaneStep, y + 2, r.plus.x1 - value, y + kPaneRowH - 2};
    return r;
}

// Строк, что помещаются от top до низа content (хотя бы одна).
int fitting_rows(const Rect& content, int top) {
    return std::max(1, (content.y2 - top + kPaneGap) / kRowStep);
}

int clamp_scroll(int scroll, int total, int visible) {
    return std::clamp(scroll, 0, std::max(0, total - visible));
}

int line_height(AboutLine line) {
    return line == AboutLine::Description ? kDescriptionRows * kRowStep - kPaneGap : kPaneRowH;
}

}  // namespace

// ---- Выбор и сверка ----

int StudioPanes::stage_in(const StudioState& s) const {
    return std::clamp(stage_, 0, std::max(0, static_cast<int>(s.stages.size()) - 1));
}

int StudioPanes::variant_in(const StudioState& s) const {
    if (s.stages.empty()) return 0;
    const Stage& stage = s.stages.at(static_cast<std::size_t>(stage_in(s)));
    return std::clamp(variant_, 0, std::max(0, static_cast<int>(stage.variants.size()) - 1));
}

void StudioPanes::sync(const Studio& studio) {
    const StudioState s = studio.state();
    stage_ = stage_in(s);
    variant_ = variant_in(s);
    if (seen_ && *seen_ == s) return;
    // Поля — как в сценарии: его правили не набором.
    name_ = s.name;
    description_ = s.about.description;
    tags_ = tags_text(s.about.tags);
    author_ = s.about.author;
    seen_ = s;
}

void StudioPanes::reset() {
    stage_ = 0;
    variant_ = 0;
    scroll_ = {};
    presets_open_ = false;
    marks_.clear();
    typing_.reset();
    seen_.reset();
}

void StudioPanes::mark_variant(const Studio& studio) {
    // Заготовка, равная варианту, отмечена сразу (D-92).
    marks_.clear();
    const StudioState s = studio.state();
    if (s.stages.empty()) return;
    const MeasureOptions& o = s.stages.at(static_cast<std::size_t>(stage_in(s)))
                                  .variants.at(static_cast<std::size_t>(variant_in(s)));
    if (const std::optional<int> same = preset_index(o)) marks_.push_back(*same);
}

// ---- Виды ----

OptionsView StudioPanes::options_view(const Rect& content, const Studio& studio) const {
    OptionsView v;
    const int first = content.y1 + kPaneGap;
    v.presets = {content.x1 + kPanePad, first, content.x2 - kPanePad, first + kPaneRowH};
    const StudioState s = studio.state();
    if (s.stages.empty()) return v;
    const MeasureOptions& o = s.stages.at(static_cast<std::size_t>(stage_in(s)))
                                  .variants.at(static_cast<std::size_t>(variant_in(s)));
    const std::vector<OptionRow> rows = shown_rows(o);
    const int top = v.presets.y2 + kPaneGap;
    const int visible = fitting_rows(content, top);
    v.total = static_cast<int>(rows.size());
    v.scroll = clamp_scroll(scroll_.at(kScrollOptions), v.total, visible);
    for (int i = 0; i < visible && v.scroll + i < v.total; ++i)
        v.rows.emplace_back(rows.at(static_cast<std::size_t>(v.scroll + i)),
                            pane_row(content, top, i));
    if (presets_open_) {
        const int from = clamp_scroll(scroll_.at(kScrollPresets), kPresetCount, visible);
        for (int i = 0; i < visible && from + i < kPresetCount; ++i)
            v.preset_items.emplace_back(from + i, pane_row(content, top, i).box);
    }
    return v;
}

StagesView StudioPanes::stages_view(const Rect& content, const Studio& studio,
                                    const Measure& measure) const {
    StagesView v;
    const StudioState s = studio.state();
    if (s.stages.empty()) return v;
    const auto stages = static_cast<int>(s.stages.size());
    const auto variants =
        static_cast<int>(s.stages.at(static_cast<std::size_t>(stage_in(s))).variants.size());
    // Вкладки по ширине окна: не шире kPaneTab; ещё можно — последняя «+».
    const auto tabs = [&](int y, std::string_view label, int count, bool more, Rect& label_rect,
                          std::vector<Rect>& out) {
        const int x1 = content.x1 + kPanePad;
        label_rect = {x1, y, x1 + measure(label) + 8, y + kPaneRowH};
        const int n = count + (more ? 1 : 0);
        const int room = content.x2 - kPanePad - label_rect.x2;
        const int w = std::clamp(room / n - kPaneGap, 8, kPaneTab);
        for (int i = 0; i < n; ++i) {
            const int x = label_rect.x2 + i * (w + kPaneGap);
            out.push_back({x, y, x + w, y + kPaneRowH});
        }
    };
    const int first = content.y1 + kPaneGap;
    tabs(first, tr("Этап:"), stages, stages < kMaxStages, v.stage_label, v.stage_tabs);
    tabs(first + kRowStep, tr("Вариант:"), variants, variants < kMaxVariants, v.variant_label,
         v.variant_tabs);
    const int top = first + 2 * kRowStep;
    const int visible = fitting_rows(content, top);
    v.total = kStageRows;
    v.scroll = clamp_scroll(scroll_.at(kScrollStages), v.total, visible);
    for (int i = 0; i < visible && v.scroll + i < v.total; ++i)
        v.rows.emplace_back(static_cast<StageRow>(v.scroll + i), pane_row(content, top, i));
    return v;
}

AboutView StudioPanes::about_view(const Rect& content) const {
    AboutView v;
    // Всё помещается — без прокрутки.
    int height = 0;
    for (int i = 0; i < kAboutLines; ++i)
        height += line_height(static_cast<AboutLine>(i)) + kPaneGap;
    const bool fits = height + kPaneGap <= content.y2 - content.y1;
    v.scroll = fits ? 0 : std::clamp(scroll_.at(kScrollAbout), 0, kAboutLines - 1);
    int y = content.y1 + kPaneGap;
    for (int i = v.scroll; i < kAboutLines; ++i) {
        const auto line = static_cast<AboutLine>(i);
        const int h = line_height(line);
        if (y + h > content.y2 && !v.lines.empty()) break;
        v.lines.emplace_back(line, Rect{content.x1 + kPanePad, y, content.x2 - kPanePad, y + h});
        y += h + kPaneGap;
    }
    return v;
}

// ---- Щелчки ----

void StudioPanes::click(DockWindow w, Studio& studio, Vec2 p, const Rect& content,
                        const Measure& measure) {
    sync(studio);
    switch (w) {
        case DockWindow::Options: click_options(studio, p, content); break;
        case DockWindow::Stages: click_stages(studio, p, content, measure); break;
        case DockWindow::About: click_about(studio, p, content); break;
        case DockWindow::Scenarios:
        case DockWindow::Presets:
        case DockWindow::Code:
        case DockWindow::Preview:
        case DockWindow::Ai: break;
    }
    sync(studio);
}

void StudioPanes::click_options(Studio& studio, Vec2 p, const Rect& content) {
    const OptionsView v = options_view(content, studio);
    // Открытый список: щелчок по заготовке — отметка, мимо — закрыть.
    if (presets_open_) {
        for (const auto& [index, rect] : v.preset_items) {
            if (rect.contains(p)) {
                toggle_preset(studio, index);
                return;
            }
        }
        presets_open_ = false;
        return;
    }
    if (v.presets.contains(p)) {
        presets_open_ = true;
        scroll_.at(kScrollPresets) = 0;
        mark_variant(studio);
        return;
    }
    StudioState s = studio.state();
    const int st = stage_in(s);
    const int va = variant_in(s);
    MeasureOptions& o =
        s.stages.at(static_cast<std::size_t>(st)).variants.at(static_cast<std::size_t>(va));
    for (const auto& [row, r] : v.rows) {
        if (!r.box.contains(p)) continue;
        if (option_toggles(row)) {
            toggle_option(o, row);
            studio.apply(s);
        } else if (r.minus.contains(p) || r.plus.contains(p)) {
            step_option(o, row, r.minus.contains(p) ? -1 : 1);
            // Шаги подряд одной строки — одной правкой.
            studio.apply(s, std::format("option:{}:{}:{}", st, va, static_cast<int>(row)));
        }
        return;
    }
}

void StudioPanes::toggle_preset(Studio& studio, int index) {
    if (const auto it = std::ranges::find(marks_, index); it != marks_.end()) {
        marks_.erase(it);
    } else if (preset_fits(marks_, index)) {
        marks_.push_back(index);
    } else {
        return;
    }
    // Снята последняя — опции как были.
    const std::optional<MeasureOptions> sum = preset_sum(marks_);
    if (!sum) return;
    StudioState s = studio.state();
    s.stages.at(static_cast<std::size_t>(stage_in(s)))
        .variants.at(static_cast<std::size_t>(variant_in(s))) = *sum;
    studio.apply(s, "presets");
}

void StudioPanes::click_stages(Studio& studio, Vec2 p, const Rect& content,
                               const Measure& measure) {
    const StagesView v = stages_view(content, studio, measure);
    StudioState s = studio.state();
    const int st = stage_in(s);
    const int va = variant_in(s);
    std::vector<Stage>& stages = s.stages;
    Stage& stage = stages.at(static_cast<std::size_t>(st));
    const MeasureOptions shown = stage.variants.at(static_cast<std::size_t>(va));
    const auto select = [&](int new_stage, int new_variant) {
        stage_ = new_stage;
        variant_ = new_variant;
        presets_open_ = false;
    };
    for (int i = 0; i < static_cast<int>(v.stage_tabs.size()); ++i) {
        if (!v.stage_tabs.at(static_cast<std::size_t>(i)).contains(p)) continue;
        if (i < static_cast<int>(stages.size())) {
            select(i, 0);
            return;
        }
        // «+» — после правимого этап с его вариантом, без условия.
        stages.insert(stages.begin() + st + 1, stage_of(shown));
        studio.apply(s);
        select(st + 1, 0);
        return;
    }
    for (int i = 0; i < static_cast<int>(v.variant_tabs.size()); ++i) {
        if (!v.variant_tabs.at(static_cast<std::size_t>(i)).contains(p)) continue;
        if (i < static_cast<int>(stage.variants.size())) {
            select(st, i);
            return;
        }
        // «+» — копия правимого варианта в конец этапа.
        stage.variants.push_back(shown);
        studio.apply(s);
        select(st, static_cast<int>(stage.variants.size()) - 1);
        return;
    }
    for (const auto& [row, r] : v.rows) {
        if (!r.box.contains(p)) continue;
        const int step = r.minus.contains(p) ? -1 : r.plus.contains(p) ? 1 : 0;
        switch (row) {
            case StageRow::Accuracy:
            case StageRow::Reaction:
            case StageRow::Hold:
            case StageRow::Attempts:
            case StageRow::AdaptEasy:
            case StageRow::AdaptHard:
            case StageRow::AdaptSteps:
                if (step == 0) return;
                step_stage(stage, row, step);
                studio.apply(s, std::format("stage:{}:{}", st, static_cast<int>(row)));
                return;
            // «Усложнять» (D-100): щелчок — следующая опция варианта.
            case StageRow::Adapt:
                cycle_adaptation(stage, shown);
                studio.apply(s);
                return;
            case StageRow::Move: {
                const int to = st + step;
                if (step == 0 || to < 0 || to >= static_cast<int>(stages.size())) return;
                std::swap(stages.at(static_cast<std::size_t>(st)),
                          stages.at(static_cast<std::size_t>(to)));
                studio.apply(s);
                select(to, va);
                return;
            }
            case StageRow::DeleteStage:
                if (stages.size() < 2) return;
                stages.erase(stages.begin() + st);
                studio.apply(s);
                select(std::min(st, static_cast<int>(stages.size()) - 1), 0);
                return;
            case StageRow::DeleteVariant:
                if (stage.variants.size() < 2) return;
                stage.variants.erase(stage.variants.begin() + va);
                studio.apply(s);
                select(st, std::min(va, static_cast<int>(stage.variants.size()) - 1));
                return;
        }
    }
}

void StudioPanes::click_about(Studio& studio, Vec2 p, const Rect& content) {
    for (const auto& [line, rect] : about_view(content).lines) {
        if (!rect.contains(p)) continue;
        switch (line) {
            case AboutLine::Name:
            case AboutLine::Description:
            case AboutLine::Tags:
            case AboutLine::Author: typing_ = line; return;
            // Сложность — щелчком по кругу: нет, лёгкая … эксперт (D-102).
            case AboutLine::Difficulty: {
                StudioState s = studio.state();
                s.about.difficulty = next_difficulty(s.about.difficulty);
                studio.apply(s);
                return;
            }
            case AboutLine::Version: return;
        }
    }
    // Мимо полей — набора нет.
    leave_field();
}

void StudioPanes::wheel(DockWindow w, const Studio& studio, int notches, const Rect& content,
                        const Measure& measure) {
    switch (w) {
        case DockWindow::Options: {
            const OptionsView v = options_view(content, studio);
            if (presets_open_) {
                const auto visible = static_cast<int>(v.preset_items.size());
                scroll_.at(kScrollPresets) =
                    clamp_scroll(scroll_.at(kScrollPresets) - notches, kPresetCount, visible);
            } else {
                const auto visible = static_cast<int>(v.rows.size());
                scroll_.at(kScrollOptions) = clamp_scroll(v.scroll - notches, v.total, visible);
            }
            break;
        }
        case DockWindow::Stages: {
            const StagesView v = stages_view(content, studio, measure);
            const auto visible = static_cast<int>(v.rows.size());
            scroll_.at(kScrollStages) = clamp_scroll(v.scroll - notches, v.total, visible);
            break;
        }
        case DockWindow::About:
            scroll_.at(kScrollAbout) =
                std::clamp(about_view(content).scroll - notches, 0, kAboutLines - 1);
            break;
        case DockWindow::Scenarios:
        case DockWindow::Presets:
        case DockWindow::Code:
        case DockWindow::Preview:
        case DockWindow::Ai: break;
    }
}

// ---- Набор ----

std::string* StudioPanes::field_text(AboutLine line) {
    switch (line) {
        case AboutLine::Name: return &name_;
        case AboutLine::Description: return &description_;
        case AboutLine::Tags: return &tags_;
        case AboutLine::Author: return &author_;
        case AboutLine::Difficulty:
        case AboutLine::Version: break;
    }
    return nullptr;
}

const std::string& StudioPanes::field(AboutLine line) const {
    switch (line) {
        case AboutLine::Name: return name_;
        case AboutLine::Description: return description_;
        case AboutLine::Tags: return tags_;
        case AboutLine::Author: return author_;
        case AboutLine::Difficulty:
        case AboutLine::Version: break;
    }
    return none_;
}

void StudioPanes::commit_field(Studio& studio) {
    if (!typing_) return;
    StudioState s = studio.state();
    switch (*typing_) {
        case AboutLine::Name: s.name = name_; break;
        case AboutLine::Description: s.about.description = description_; break;
        case AboutLine::Tags: s.about.tags = parse_tags(tags_); break;
        case AboutLine::Author: s.about.author = author_; break;
        case AboutLine::Difficulty:
        case AboutLine::Version: return;
    }
    // Набор в поле подряд — одной правкой.
    studio.apply(s, std::format("about:{}", static_cast<int>(*typing_)));
    // Поле — как набрано: сценарий теперь тот, что оно видит.
    seen_ = studio.state();
}

void StudioPanes::text(Studio& studio, const TextInput& text) {
    if (!typing_) return;
    sync(studio);
    switch (*typing_) {
        case AboutLine::Name: name_ = append_name(name_, text.text); break;
        case AboutLine::Description:
            description_ = append_text(description_, text.text, kMaxDescription);
            break;
        case AboutLine::Tags: tags_ = append_text(tags_, text.text, kMaxTagsInput); break;
        case AboutLine::Author: author_ = append_text(author_, text.text, kMaxAuthor); break;
        case AboutLine::Difficulty:
        case AboutLine::Version: return;
    }
    commit_field(studio);
}

bool StudioPanes::key(Studio& studio, const KeyInput& key) {
    if (!typing_) return false;
    sync(studio);
    switch (key.key) {
        case Key::Backspace:
            if (std::string* f = field_text(*typing_)) *f = drop_last_char(*f);
            commit_field(studio);
            return true;
        case Key::Enter:
        case Key::Tab:
            // Следующее поле; за автором — набора нет.
            switch (*typing_) {
                case AboutLine::Name: typing_ = AboutLine::Description; break;
                case AboutLine::Description: typing_ = AboutLine::Tags; break;
                case AboutLine::Tags: typing_ = AboutLine::Author; break;
                case AboutLine::Author:
                case AboutLine::Difficulty:
                case AboutLine::Version: leave_field(); break;
            }
            return true;
        case Key::Escape: leave_field(); return true;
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
        case Key::Shortcut: return false;
    }
    return false;
}

void StudioPanes::leave_field() {
    typing_.reset();
    // Поля — как в сценарии (очищенные).
    seen_.reset();
}

}  // namespace aim::core
