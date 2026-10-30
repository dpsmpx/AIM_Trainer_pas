#include "core/dock.h"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>

#include "core/lang.h"
#include "core/text.h"

namespace aim::core {

namespace {

constexpr std::array<std::string_view, kDockWindows> kKeys{
    "scenarios", "presets", "options", "stages", "about", "code", "preview", "ai"};
constexpr std::array<int, kDockWindows> kColumnOf{0, 0, 1, 1, 1, 2, 2, 2};

DockWindow window_of(int i) {
    return static_cast<DockWindow>(i);
}
std::size_t at(DockWindow w) {
    return static_cast<std::size_t>(w);
}

// total пикселей — по долям weights, каждому не меньше min, если места
// хватает; остаток округления — последнему.
std::vector<int> distribute(int total, const std::vector<int>& weights, int min) {
    const std::size_t n = weights.size();
    std::vector<int> sizes(n, 0);
    if (n == 0 || total <= 0) return sizes;
    std::vector<bool> fixed(n, false);
    if (static_cast<long long>(min) * static_cast<long long>(n) > total) min = 0;
    for (std::size_t pass = 0; pass <= n; ++pass) {
        long long rest = total;
        long long sum = 0;
        for (std::size_t i = 0; i < n; ++i) {
            if (fixed[i]) {
                rest -= min;
            } else {
                sum += std::max(weights[i], 1);
            }
        }
        bool again = false;
        for (std::size_t i = 0; i < n; ++i) {
            if (fixed[i]) {
                sizes[i] = min;
                continue;
            }
            sizes[i] = static_cast<int>(rest * std::max(weights[i], 1) / std::max(sum, 1LL));
            if (sizes[i] < min) {
                fixed[i] = true;
                again = true;
            }
        }
        if (!again) break;
    }
    int used = 0;
    for (const int s : sizes)
        used += s;
    // Остаток — последнему не закреплённому, а нет таких — последнему.
    std::size_t last = n - 1;
    for (std::size_t i = n; i-- > 0;) {
        if (!fixed[i]) {
            last = i;
            break;
        }
    }
    sizes[last] += total - used;
    return sizes;
}

// Где что — вместе с соседями разделителей и их размерами: для
// перетаскивания.
struct Split {
    DockSplitter splitter;
    int first = 0;
    int second = 0;
    int first_px = 0;
    int second_px = 0;
};
struct Geometry {
    std::vector<DockPane> panes;
    std::vector<Split> splits;
    std::vector<DockLabel> labels;
};

Geometry geometry(const DockLayout& l, const Rect& area, const Measure& measure) {
    Geometry g;
    Rect body = area;
    if (std::ranges::any_of(l.collapsed, [](bool c) { return c; })) {
        const Rect strip{area.x1, area.y2 - kDockLabelStrip, area.x2, area.y2};
        body.y2 = strip.y1 - kDockGap;
        int x = strip.x1;
        for (int i = 0; i < kDockWindows; ++i) {
            if (!l.collapsed.at(static_cast<std::size_t>(i))) continue;
            const int w = measure(dock_title(window_of(i))) + 12;
            g.labels.push_back({.window = window_of(i), .rect = {x, strip.y1, x + w, strip.y2}});
            x += w + kDockGap;
        }
    }
    // Столбцы, где есть развёрнутое окно.
    std::vector<int> columns;
    std::vector<int> weights;
    for (int c = 0; c < kDockColumns; ++c) {
        for (int i = 0; i < kDockWindows; ++i) {
            if (kColumnOf.at(static_cast<std::size_t>(i)) == c &&
                !l.collapsed.at(static_cast<std::size_t>(i))) {
                columns.push_back(c);
                weights.push_back(l.columns.at(static_cast<std::size_t>(c)));
                break;
            }
        }
    }
    if (columns.empty()) return g;
    const int gaps = kDockGap * static_cast<int>(columns.size() - 1);
    const std::vector<int> widths = distribute(body.x2 - body.x1 - gaps, weights, kDockMinWidth);
    int x = body.x1;
    for (std::size_t k = 0; k < columns.size(); ++k) {
        const int c = columns[k];
        const Rect col{x, body.y1, x + widths[k], body.y2};
        if (k + 1 < columns.size())
            g.splits.push_back({.splitter = {.kind = DockSplitter::Kind::Column,
                                             .index = c,
                                             .rect = {col.x2, body.y1, col.x2 + kDockGap, body.y2}},
                                .first = c,
                                .second = columns[k + 1],
                                .first_px = widths[k],
                                .second_px = widths[k + 1]});
        x = col.x2 + kDockGap;
        // Окна столбца сверху вниз.
        std::vector<int> windows;
        std::vector<int> heights;
        for (int i = 0; i < kDockWindows; ++i) {
            if (kColumnOf.at(static_cast<std::size_t>(i)) != c ||
                l.collapsed.at(static_cast<std::size_t>(i)))
                continue;
            windows.push_back(i);
            heights.push_back(l.heights.at(static_cast<std::size_t>(i)));
        }
        const int row_gaps = kDockGap * static_cast<int>(windows.size() - 1);
        const std::vector<int> hs = distribute(col.y2 - col.y1 - row_gaps, heights, kDockMinHeight);
        int y = col.y1;
        for (std::size_t j = 0; j < windows.size(); ++j) {
            const Rect frame{col.x1, y, col.x2, y + hs[j]};
            g.panes.push_back(
                {.window = window_of(windows[j]),
                 .frame = frame,
                 .title = {frame.x1, frame.y1, frame.x2, frame.y1 + kDockTitle},
                 .collapse = {frame.x2 - kDockTitle, frame.y1, frame.x2, frame.y1 + kDockTitle},
                 .content = {frame.x1, std::min(frame.y1 + kDockTitle, frame.y2), frame.x2,
                             frame.y2}});
            if (j + 1 < windows.size())
                g.splits.push_back(
                    {.splitter = {.kind = DockSplitter::Kind::Row,
                                  .index = windows[j],
                                  .rect = {col.x1, frame.y2, col.x2, frame.y2 + kDockGap}},
                     .first = windows[j],
                     .second = windows[j + 1],
                     .first_px = hs[j],
                     .second_px = hs[j + 1]});
            y = frame.y2 + kDockGap;
        }
    }
    return g;
}

std::string joined(std::span<const int> values) {
    std::string out;
    for (const int v : values) {
        if (!out.empty()) out += ',';
        out += std::to_string(v);
    }
    return out;
}

// count долей через запятую, каждая — 1…kDockMaxWeight; иначе пусто.
template <std::size_t N>
std::optional<std::array<int, N>> weights_of(std::string_view text) {
    const std::vector<std::string_view> parts = split(text, ',');
    if (parts.size() != N) return std::nullopt;
    std::array<int, N> out{};
    for (std::size_t i = 0; i < N; ++i) {
        const std::optional<int> v = parse_int(trim(parts[i]));
        if (!v || *v < 1 || *v > kDockMaxWeight) return std::nullopt;
        out[i] = *v;
    }
    return out;
}

}  // namespace

std::string_view dock_key(DockWindow w) {
    return kKeys.at(at(w));
}

std::optional<DockWindow> parse_dock_key(std::string_view key) {
    for (int i = 0; i < kDockWindows; ++i)
        if (kKeys.at(static_cast<std::size_t>(i)) == key) return window_of(i);
    return std::nullopt;
}

std::string_view dock_title(DockWindow w) {
    switch (w) {
        case DockWindow::Scenarios: return tr("Сценарии");
        case DockWindow::Presets: return tr("Предустановленные");
        case DockWindow::Options: return tr("Опции");
        case DockWindow::Stages: return tr("Этапы");
        case DockWindow::About: return tr("О сценарии");
        case DockWindow::Code: return tr("Код");
        case DockWindow::Preview: return tr("Предпросмотр");
        case DockWindow::Ai: return tr("Нейросеть");
    }
    return {};
}

int dock_column(DockWindow w) {
    return kColumnOf.at(at(w));
}

DockLayout default_dock_layout() {
    return {.columns = {240, 380, 380},
            .heights = {600, 400, 450, 330, 220, 550, 250, 200},
            .collapsed = {}};
}

DockView Dock::view(const Rect& area, const Measure& measure) const {
    Geometry g = geometry(layout_, area, measure);
    DockView v{.panes = std::move(g.panes), .splitters = {}, .labels = std::move(g.labels)};
    v.splitters.reserve(g.splits.size());
    for (const Split& s : g.splits)
        v.splitters.push_back(s.splitter);
    return v;
}

DockHit Dock::hit(Vec2 p, const Rect& area, const Measure& measure) const {
    const DockView v = view(area, measure);
    for (const DockLabel& l : v.labels)
        if (l.rect.contains(p))
            return {.kind = DockHit::Kind::Label, .window = l.window, .splitter = {}};
    for (const DockSplitter& s : v.splitters)
        if (s.rect.contains(p))
            return {.kind = DockHit::Kind::Splitter, .window = {}, .splitter = s};
    for (const DockPane& pane : v.panes) {
        if (pane.collapse.contains(p))
            return {.kind = DockHit::Kind::Collapse, .window = pane.window, .splitter = {}};
        if (pane.frame.contains(p))
            return {.kind = DockHit::Kind::Pane, .window = pane.window, .splitter = {}};
    }
    return {};
}

void Dock::collapse(DockWindow w) {
    layout_.collapsed.at(at(w)) = true;
    drag_.reset();
}

void Dock::expand(DockWindow w) {
    layout_.collapsed.at(at(w)) = false;
    drag_.reset();
}

DockHit Dock::press(Vec2 p, const Rect& area, const Measure& measure) {
    const DockHit h = hit(p, area, measure);
    switch (h.kind) {
        case DockHit::Kind::Collapse: collapse(h.window); break;
        case DockHit::Kind::Label: expand(h.window); break;
        case DockHit::Kind::Splitter: {
            const Geometry g = geometry(layout_, area, measure);
            for (const Split& s : g.splits) {
                if (s.splitter.kind != h.splitter.kind || s.splitter.index != h.splitter.index)
                    continue;
                const bool column = s.splitter.kind == DockSplitter::Kind::Column;
                const auto weight = [&](int i) {
                    return column ? layout_.columns.at(static_cast<std::size_t>(i))
                                  : layout_.heights.at(static_cast<std::size_t>(i));
                };
                drag_ = Drag{.kind = s.splitter.kind,
                             .first = s.first,
                             .second = s.second,
                             .start = column ? p.x : p.y,
                             .first_px = s.first_px,
                             .second_px = s.second_px,
                             .first_weight = weight(s.first),
                             .second_weight = weight(s.second)};
            }
            break;
        }
        case DockHit::Kind::None:
        case DockHit::Kind::Pane: break;
    }
    return h;
}

void Dock::drag(Vec2 p) {
    if (!drag_) return;
    const Drag& d = *drag_;
    const bool column = d.kind == DockSplitter::Kind::Column;
    const int min = column ? kDockMinWidth : kDockMinHeight;
    const int total = d.first_px + d.second_px;
    if (total < 2 * min || total <= 0) return;
    const auto delta = static_cast<int>((column ? p.x : p.y) - d.start);
    const int first = std::clamp(d.first_px + delta, min, total - min);
    // Сумма долей пары — прежняя: прочие окна не сдвигаются.
    const int weights = d.first_weight + d.second_weight;
    int a = static_cast<int>(static_cast<long long>(weights) * first / total);
    a = std::clamp(a, 1, std::max(1, weights - 1));
    const int b = std::max(1, weights - a);
    if (column) {
        layout_.columns.at(static_cast<std::size_t>(d.first)) = a;
        layout_.columns.at(static_cast<std::size_t>(d.second)) = b;
    } else {
        layout_.heights.at(static_cast<std::size_t>(d.first)) = a;
        layout_.heights.at(static_cast<std::size_t>(d.second)) = b;
    }
}

std::vector<std::pair<std::string, std::string>> dock_lines(const DockLayout& layout) {
    std::string collapsed;
    for (int i = 0; i < kDockWindows; ++i) {
        if (!layout.collapsed.at(static_cast<std::size_t>(i))) continue;
        if (!collapsed.empty()) collapsed += ',';
        collapsed += dock_key(window_of(i));
    }
    return {{"DockColumns", joined(layout.columns)},
            {"DockHeights", joined(layout.heights)},
            {"DockCollapsed", collapsed}};
}

std::optional<DockLayout> parse_dock(std::string_view columns, std::string_view heights,
                                     std::string_view collapsed) {
    const auto c = weights_of<kDockColumns>(columns);
    const auto h = weights_of<kDockWindows>(heights);
    if (!c || !h) return std::nullopt;
    DockLayout l{.columns = *c, .heights = *h, .collapsed = {}};
    if (!trim(collapsed).empty()) {
        for (const std::string_view word : split(collapsed, ','))
            if (const std::optional<DockWindow> w = parse_dock_key(trim(word)))
                l.collapsed.at(at(*w)) = true;
    }
    return l;
}

}  // namespace aim::core
