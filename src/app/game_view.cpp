#include "app/game_view.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <numbers>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "app/draw_util.h"
#include "app/panels_view.h"
#include "app/peek_view.h"
#include "core/lang.h"
#include "core/layout.h"
#include "core/records.h"
#include "core/rules.h"
#include "core/scenario_run.h"
#include "core/scenario_totals.h"
#include "core/scenarios.h"
#include "core/screen.h"

namespace aim::app {

namespace {

constexpr int kW = core::kWindowWidth;
constexpr int kH = core::kWindowHeight;

// Метка стороны на цели «по цвету» (D-48): полукольцо внутри цели — у ЛКМ
// слева, у ПКМ справа; не только цвет говорит, какой кнопкой жать.
void side_mark(Canvas& c, core::Rgba color, int x, int y, int r, int button) {
    // Углы окна (y вниз): от низа (π/2) через левый край до верха — левая
    // половина, ЛКМ; от верха (−π/2) через правый край — правая, ПКМ; от
    // правого края (0) через низ — нижняя, кнопка 4; от левого (π) через
    // верх — верхняя, кнопка 5 (D-55).
    constexpr double kPi = std::numbers::pi;
    const std::array<double, 4> starts{kPi / 2, -kPi / 2, 0.0, kPi};
    const double from = starts.at(static_cast<std::size_t>(std::clamp(button, 0, 3)));
    c.arc(x, y, r * 0.72, from, std::numbers::pi,
          {.color = color, .width = std::max(2, round_int(r * 0.14))});
}

// TCircle.Render.
void render_target(Canvas& c, const core::Theme& theme, const core::Game& game,
                   const core::Target& t, core::Nanoseconds now) {
    const int r = t.drawn_radius(now);
    if (r <= 0) return;
    const int x = round_int(t.center().x);
    const int y = round_int(t.center().y);
    if (t.is_bomb()) {
        c.fill_circle(x, y, r, theme.bomb);
        const Pen cross{.color = theme.bomb_cross, .width = 3};
        const int k = round_int(r * 0.5);
        c.line(x - k, y - k, x + k, y + k, cross);
        c.line(x - k, y + k, x + k, y - k, cross);
        return;
    }
    const core::Rgba fill = theme.target(t.color());
    c.fill_circle(x, y, r, fill);
    // Мельче — метка не видна; цвет есть и так.
    constexpr int kMarkMinRadius = 6;
    if (game.options().buttons != core::Buttons::Left && r >= kMarkMinRadius)
        side_mark(c, theme.target_mark, x, y, r, t.color());
    if (game.options().action == core::Action::Hover) {
        // Кольцо наводки: чем ближе к засчитыванию, тем ярче.
        if (t.hover_progress() > 0) {
            const int progress = std::min(
                round_int(255.0 * core::to_ms(t.hover_progress()) / core::to_ms(t.hold())), 255);
            c.stroke_circle(x, y, r + 6, {.color = with_alpha(theme.text, progress), .width = 3});
        }
    } else if (r > 8) {
        // Зоны точности на 50 % и 25 % радиуса: цвет цели ещё раз — середина
        // плотнее, и тонкое кольцо.
        const Pen ring{.color = faded(theme.text, 90.0 / 255)};
        for (const double share : {0.5, 0.25}) {
            const int zone = round_int(r * share);
            c.fill_circle(x, y, zone, fill);
            c.stroke_circle(x, y, zone, ring);
        }
    }
}

void render_heatmap(Canvas& c, const core::Theme& theme, const core::Game& game) {
    const core::MissHeatmap& map = game.miss_heatmap();
    int most = 1;
    for (const auto& column : map)
        for (const int n : column)
            most = std::max(most, n);
    constexpr int kOriginX = 40;
    constexpr int kOriginY = kH - 150;
    constexpr int kCellW = 200 / core::kHeatmapCols;
    constexpr int kCellH = 100 / core::kHeatmapRows;

    c.text_centered(kOriginX, kOriginY - 22, kOriginX + 200, kOriginY, core::tr("Промахи"), kText,
                    theme.text_dim);
    c.fill_round_rect(kOriginX, kOriginY, kOriginX + 200, kOriginY + 100, 4, 4, theme.graph);
    for (int cx = 0; cx < core::kHeatmapCols; ++cx) {
        for (int cy = 0; cy < core::kHeatmapRows; ++cy) {
            const int n = map[static_cast<std::size_t>(cx)][static_cast<std::size_t>(cy)];
            if (n <= 0) continue;
            const int alpha = std::max(round_int(220.0 * n / most), 40);
            const int gx = kOriginX + cx * kCellW;
            const int gy = kOriginY + cy * kCellH;
            c.fill_round_rect(gx, gy, gx + kCellW, gy + kCellH, 1, 1,
                              with_alpha(theme.target_right, alpha));
        }
    }
}

}  // namespace

void render_shoot(Canvas& c, const core::Shoot& shoot, core::Field field, core::Nanoseconds now) {
    // Чёрное и белое — не цвета темы: на видео вспышка должна быть видна
    // сразу, в любой теме (D-89).
    constexpr core::Rgba kBlack{0, 0, 0};
    constexpr core::Rgba kWhite{255, 255, 255};
    constexpr core::Rgba kDim{120, 120, 120};
    const int number = shoot.flash_number(now);
    c.clear(number > 0 ? kWhite : kBlack);
    // Номер вспышки — крупно: по нему на видео видно, какой это снимок.
    if (number > 0)
        c.text_centered(0, field.h / 2 - 100, field.w, field.h / 2 + 100, std::to_string(number),
                        kCountdown, kBlack);
    const int shots = static_cast<int>(shoot.shots().size());
    c.text_centered(
        0, field.h - 60, field.w, field.h - 36,
        core::trf("Нажимай кнопку мыши — вспышка. Вспышек: {} из {}", shots, core::kMaxShots),
        kText, number > 0 ? kBlack : kDim);
    c.text_centered(0, field.h - 34, field.w, field.h - 10,
                    core::tr("Esc — к калибровке: там — кадры с видео"), kText,
                    number > 0 ? kBlack : kDim);
}

void render_sensor(Canvas& c, const core::Sensor& s, core::Field field, core::Nanoseconds now) {
    // Чёрное и белое — не цвета темы: датчику нужна наибольшая разница, в
    // любой теме (D-89).
    constexpr core::Rgba kBlack{0, 0, 0};
    constexpr core::Rgba kWhite{255, 255, 255};
    constexpr core::Rgba kDim{150, 150, 150};
    c.clear(kBlack);
    // Полосы по kSensorStripe; смена — сдвиг на полосу: датчик видит
    // движение.
    const core::Rect sq = core::sensor_square(field);
    constexpr int kStripe = core::kSensorStripe;
    const int shift = s.shifted(now) ? kStripe : 0;
    for (int x = sq.x1 - 2 * kStripe + shift; x < sq.x2; x += 2 * kStripe) {
        const int x1 = std::max(x, sq.x1);
        const int x2 = std::min(x + kStripe, sq.x2);
        if (x2 > x1) c.fill_rect(x1, sq.y1, x2, sq.y2, kWhite);
    }
    c.stroke_round_rect(sq.x1 - 6, sq.y1 - 6, sq.x2 + 6, sq.y2 + 6, 6, 6,
                        {.color = kDim, .width = 2});
    std::string first;
    std::string second;
    switch (s.step()) {
        case core::SensorStep::Choose:
            first = core::tr("Вторая мышь — датчик. Нажми любую её кнопку:");
            second = core::tr("так программа узнает, какая мышь — датчик");
            break;
        case core::SensorStep::Poll:
            first = core::tr("Поводи этой мышью по столу, пока не сменится надпись:");
            second = core::tr("программа узнаёт частоту её опроса");
            break;
        case core::SensorStep::Place:
            first = core::tr("Положи её датчиком на квадрат с полосами и не трогай");
            second = core::tr("Пробел — начать; яркость экрана — побольше");
            break;
        case core::SensorStep::Flips:
            first = core::trf("Не трогай мышь. Смен: {} из {}, замечено: {}", s.flips_done(now),
                              core::kSensorFlips, s.seen());
            second = core::tr("полосы сдвигаются, программа ждёт отчётов мыши");
            break;
        case core::SensorStep::Done: {
            first = core::trf("Готово: замечено {} из {}", s.seen(), core::kSensorFlips);
            const std::optional<double> corr = s.correction_ms();
            second = corr ? core::trf("Поправка монитора: {:.1f} мс · Esc — к калибровке", *corr)
                          : std::string(core::tr("Замечено мало: проверь мышь и яркость · Esc"));
            break;
        }
    }
    c.text_centered(0, sq.y2 + 20, field.w, sq.y2 + 44, first, kText, kWhite);
    c.text_centered(0, sq.y2 + 46, field.w, sq.y2 + 70, second, kText, kDim);
    if (s.step() != core::SensorStep::Done)
        c.text_centered(0, field.h - 34, field.w, field.h - 10, core::tr("Esc — к калибровке"),
                        kText, kDim);
}

// Замер здоровья (D-96): свои цвета, не из темы — всё поле почти чёрное,
// сигнал — светло-серый; надписи в паузе — приглушённые.
constexpr core::Rgba kHealthDark{.r = 0x14, .g = 0x14, .b = 0x14, .a = 255};
constexpr core::Rgba kHealthLit{.r = 0xD8, .g = 0xD8, .b = 0xD8, .a = 255};
constexpr core::Rgba kHealthText{.r = 0x8C, .g = 0x8C, .b = 0x8C, .a = 255};

// Отсчёт замера здоровья: протокол, что делать, как прервать.
void render_health_countdown(Canvas& c, const core::Flow& flow, core::Nanoseconds now) {
    c.clear(kHealthDark);
    const core::Field f = flow.field().value_or(core::Field{});
    const int w = f.w;
    const int cy = f.h / 2;
    const bool long_run = flow.options().duration_s > 300;
    c.text_centered(0, cy - 154, w, cy - 120,
                    core::tr(long_run ? "Замер здоровья, 10 минут" : "Замер здоровья, 3 минуты"),
                    kTitle, kHealthLit);
    c.text_centered(0, cy - 100, w, cy + 100, std::to_string(flow.countdown_value(now)), kCountdown,
                    kHealthLit);
    c.text_centered(0, cy + 114, w, cy + 148,
                    core::tr("Жми, как только экран посветлеет, — и только тогда"), kTitle,
                    kHealthLit);
    c.text_centered(0, cy + 156, w, cy + 180, core::tr("Esc — прервать · не медицинский диагноз"),
                    kText, kHealthText);
}

namespace {

// Этап составного сценария (D-97): «Этап 2 из 4 · попытка 2 из 3 ·
// ступень 3 из 5» — ступень «Усложнять» (D-100), на которой этап играется.
std::string stage_line(const core::ScenarioRun& run, int step) {
    std::string line = core::trf("Этап {} из {}", run.stage() + 1, run.stages());
    if (run.attempts() > 1) line += core::trf(" · попытка {} из {}", run.attempt(), run.attempts());
    if (step > 0) line += core::trf(" · ступень {} из {}", step, run.current().adapt.steps);
    return line;
}

// Ступень этапа после замера: «ступень 3 → 4»; не сдвинулась — пусто.
std::string step_move(const core::ScenarioRun& run) {
    if (run.runs().empty()) return {};
    const core::StageRun& last = run.runs().back();
    if (last.step == 0 || last.step == last.step_after) return {};
    return core::trf(" · ступень {} → {}", last.step, last.step_after);
}

// Что не выполнено в условии этапа: «точность < 80 %, медиана > 300 мс»,
// у стрейфа — «удержание < 70 %» (D-106).
std::string stage_failure(const core::Stage& stage, const core::StageResult& r) {
    std::vector<std::string> parts;
    if (r.accuracy_failed) parts.push_back(core::trf("точность < {} %", stage.pass_accuracy));
    if (r.reaction_failed) parts.push_back(core::trf("медиана > {} мс", stage.pass_reaction_ms));
    if (r.hold_failed) parts.push_back(core::trf("удержание < {} %", stage.pass_hold));
    std::string out;
    for (const std::string& p : parts)
        out += (out.empty() ? "" : ", ") + p;
    return out;
}

// Итог этапа под заголовком итога: пройден ли; что дальше — на кнопке.
std::string stage_status(const core::ScenarioRun& run) {
    const core::StageResult r = run.last().value_or(core::StageResult{});
    // Строка — со ступенью, на которой играли, и куда она сдвинулась.
    const int played = run.runs().empty() ? run.step() : run.runs().back().step;
    const std::string line = stage_line(run, played);
    if (!r.passed())
        return core::trf("{} — не пройден: {}", line, stage_failure(run.current(), r)) +
               step_move(run);
    return (run.next() == core::ScenarioRun::Next::Done
                ? core::trf("{} — пройден, сценарий пройден", line)
                : core::trf("{} — пройден", line)) +
           step_move(run);
}

}  // namespace

void render_countdown(Canvas& c, const core::Theme& theme, const core::Flow& flow,
                      std::string_view title, core::Nanoseconds now) {
    if (flow.health_running()) {
        render_health_countdown(c, flow, now);
        return;
    }
    c.clear(theme.background);
    const core::MeasureOptions& o = flow.options();
    // Посередине поля замера (D-52).
    const core::Field f = flow.field().value_or(core::Field{});
    const int w = f.w;
    const int cy = f.h / 2;
    c.text_centered(0, cy - 154, w, cy - 120, title, kTitle, theme.text);
    // Этап составного сценария и почему повтор — над именем (D-97).
    if (const core::ScenarioRun* run = flow.scenario()) {
        c.text_centered(0, cy - 190, w, cy - 156,
                        fit_text(c, stage_line(*run, run->step()), w, kTitle), kTitle,
                        theme.accent);
        if (const std::optional<core::StageResult>& retry = run->retry())
            c.text_centered(
                40, cy - 216, w - 40, cy - 192,
                fit_text(c, core::trf("Повтор: {}", stage_failure(run->current(), *retry)), w - 80),
                kText, theme.text_dim);
    }
    // Опции — до двух строк: у своего сценария их бывает много.
    c.text_centered(40, cy - 118, w - 40, cy - 74, core::describe_short(o), kText, theme.text);
    c.text_centered(0, cy - 100, w, cy + 100, std::to_string(flow.countdown_value(now)), kCountdown,
                    theme.text);
    c.text_centered(
        0, cy + 114, w, cy + 148,
        core::tr(o.stimulus == core::Stimulus::Screen ? "Жми, как только окно сменит цвет"
                 : o.stimulus == core::Stimulus::Sound ? "Жми, как только услышишь тон"
                                                       : "Приготовься!"),
        kTitle, theme.text);
}

// Ячейка панели замера (D-43): подпись и значение в одну строку; поле
// значения — по самому длинному значению (widest): цифры DejaVu одной
// ширины, так что значение у правого края поля не прыгает.
struct HudCell {
    std::string label;
    std::string value;
    std::string_view widest;
};

// Ячейки панели: у ускорения — ещё ступень (D-57).
std::vector<HudCell> hud_cells(const core::Game& game, int fps, core::Nanoseconds now) {
    const auto ms_text = [](double v) { return core::trf("{} мс", round_int(v)); };
    const core::MeasureOptions& o = game.options();
    HudCell ending =
        o.ending == core::Ending::Time
            ? HudCell{std::string(core::tr("Время")),
                      core::trf("{} с", (game.time_left(now) + core::ms(999)) / core::ms(1000)),
                      core::tr("300 с")}
            : HudCell{std::string(core::tr("Жизни")),
                      std::to_string(std::max(game.lives_left(), 0)), "30"};
    if (game.strafe()) {
        // Стрейф (D-103): удержание этого захода, возврат после разворота,
        // пропущенные.
        const std::optional<double> hold = game.hold_now();
        const std::optional<double> back = game.return_median_ms();
        return {{"FPS", std::to_string(fps), "9999"},
                {std::string(core::tr("Удержание")),
                 hold ? std::format("{} %", round_int(*hold * 100.0)) : std::string("—"), "100 %"},
                {std::string(core::tr("Возврат")), back ? ms_text(*back) : std::string("—"),
                 core::tr("9999 мс")},
                {std::string(core::tr("Пропущено")), std::to_string(game.expired()), "999"},
                std::move(ending)};
    }
    if (game.signal_stimulus() || game.peek_stimulus()) {
        // Замеры реакции: на цвет, на звук (D-85) и 3D-выглядывание (D-58);
        // реакция — чистая (D-75).
        const std::vector<core::Nanoseconds> net = game.net_reactions();
        const double last = net.empty() ? 0.0 : core::to_ms(net.back());
        std::vector<HudCell> cells{
            {"FPS", std::to_string(fps), "9999"},
            // У волны (D-103) — время на противника.
            {std::string(core::tr(o.wave ? "Время" : "Реакция")), ms_text(last),
             core::tr("9999 мс")},
            {std::string(core::tr("Медиана")), ms_text(game.median_net_ms()), core::tr("9999 мс")},
            // У 3D и выбора кнопки (D-84) промахи — не только фальстарты.
            {std::string(core::tr(game.peek_stimulus() || o.choice != core::Buttons::Left
                                      ? "Промахи"
                                      : "Фальстарты")),
             std::to_string(game.misses()), "999"},
            std::move(ending)};
        if (o.speedup)
            cells.push_back(
                {std::string(core::tr("Ступень")), std::to_string(game.speed_step()), "99"});
        return cells;
    }
    std::vector<HudCell> cells{
        {"FPS", std::to_string(fps), "9999"},
        {std::string(core::tr("Очки")), std::to_string(game.score()), "99999"},
        {std::string(core::tr("Точность")), one_decimal(game.accuracy()) + "%", "100.0%"},
        {std::string(core::tr("Средняя")), ms_text(game.avg_net_ms()), core::tr("9999 мс")},
        std::move(ending)};
    if (o.speedup)
        cells.push_back(
            {std::string(core::tr("Ступень")), std::to_string(game.speed_step()), "99"});
    return cells;
}

// Панель замера внизу поля f: ячейки по ширине текста, посередине.
void render_hud(Canvas& c, const core::Theme& theme, core::Field f,
                const std::vector<HudCell>& cells) {
    int pad = 10;   // от края ячейки до текста
    int gap = 8;    // между подписью и значением
    int space = 8;  // между ячейками
    const int line_h = c.line_height(kText);
    const int h = line_h + 12;
    const int y = f.h - 16 - h;
    std::vector<int> text_w(cells.size());
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const HudCell& cell = cells.at(i);
        const int field =
            std::max(c.text_width(cell.widest, kText), c.text_width(cell.value, kText));
        text_w.at(i) = c.text_width(cell.label, kText) + field;
    }
    const auto total_width = [&] {
        int sum = space * (static_cast<int>(cells.size()) - 1);
        for (const int w : text_w)
            sum += w + gap + 2 * pad;
        return sum;
    };
    // Шесть ячеек (ступень ускорения, D-57) на поле 800 — теснее.
    if (total_width() > f.w - 32) {
        pad = 6;
        gap = 6;
        space = 4;
    }
    const int total = total_width();
    std::vector<int> widths(cells.size());
    for (std::size_t i = 0; i < cells.size(); ++i)
        widths.at(i) = text_w.at(i) + gap + 2 * pad;
    int x = (f.w - total) / 2;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const HudCell& cell = cells.at(i);
        const int w = widths.at(i);
        c.fill_round_rect(x, y, x + w, y + h, 12, 12, theme.hud);
        const int ty = y + (h - line_h) / 2;
        c.text(x + pad, ty, cell.label, kText, theme.label);
        c.text(x + w - pad - c.text_width(cell.value, kText), ty, cell.value, kText, theme.text);
        x += w + space;
    }
}

void show_event(Effects& effects, const core::GameEvent& g, core::Stimulus stimulus,
                core::Field field, const core::Theme& th, core::Random& rng,
                core::Nanoseconds now) {
    const int x = core::round_half_even(g.position.x);
    const int y = core::round_half_even(g.position.y);
    const core::Rgba color = th.target(g.color);
    // Надписи замеров реакции — посреди окна; у 3D — под прицелом, чтобы не
    // закрывать его (D-58).
    const int label_y = field.h / 2 + (stimulus == core::Stimulus::Peek ? 70 : 0);
    switch (g.kind) {
        case core::GameEventKind::Hit:
            if (stimulus != core::Stimulus::Target) {
                // Реакция — надписью, чистая (D-75).
                effects.label(field.w / 2, label_y, core::trf("{:.0f} мс", core::to_ms(g.net)),
                              th.text, now);
                break;
            }
            effects.hit(x, y, color, th.text, g.points, rng, now);
            break;
        case core::GameEventKind::FalseStart:
            effects.label(field.w / 2, label_y, std::string(core::tr("Фальстарт")), th.warn, now);
            break;
        case core::GameEventKind::Tracked:
            // Стрейф (D-103): заход засчитан — доля удержания под прицелом.
            if (stimulus == core::Stimulus::Peek) {
                effects.label(field.w / 2, label_y,
                              core::trf("Удержание {} %", round_int(g.accuracy * 100.0)), th.good,
                              now);
                break;
            }
            effects.hit(x, y, color, th.text, g.points, rng, now);
            break;
        case core::GameEventKind::Miss:
            // У замера на цвет промах — не та кнопка (D-84).
            if (stimulus == core::Stimulus::Screen)
                effects.label(field.w / 2, label_y, std::string(core::tr("Не та кнопка")), th.warn,
                              now);
            break;
        case core::GameEventKind::Tone:
        case core::GameEventKind::Cue:
        case core::GameEventKind::Bomb:
        case core::GameEventKind::Expired: break;
    }
}

void render_game(Canvas& c, const core::Theme& theme, const core::Game& game, Effects& effects,
                 const CursorTrail& trail, int fps, core::Nanoseconds now, bool hud,
                 core::TextureSet textures) {
    if (game.health()) {
        // Замер здоровья (D-88, D-96): только поле своих цветов и, первую
        // секунду паузы, — чистая реакция ответа, «рано» или «нет ответа».
        c.clear(game.signal_lit(now) ? kHealthLit : kHealthDark);
        if (const std::optional<core::Game::Feedback> fb = game.health_feedback(now)) {
            const core::Field f = game.field();
            const std::string text =
                fb->kind == core::ProbeKind::Response     ? core::trf("{:.0f} мс", fb->net_ms)
                : fb->kind == core::ProbeKind::FalseStart ? std::string(core::tr("Рано"))
                                                          : std::string(core::tr("Нет ответа"));
            c.text_centered(0, f.h / 2 - 30, f.w, f.h / 2 + 30, text, kHeadline, kHealthText);
        }
        return;
    }
    const bool screen = game.screen_stimulus();
    if (game.peek_stimulus()) {
        // 3D-сцена и прицел (D-58).
        render_peek(c, theme, game, now, textures);
    } else {
        // Замер на цвет: окно целиком — фон или сигнал (D-37); у выбора
        // кнопки (D-84) — цветом цели нужной кнопки и с её меткой стороны
        // (D-48) во всё поле.
        const bool lit = screen && game.signal_lit(now);
        const bool choice = screen && game.options().choice != core::Buttons::Left;
        c.clear(!lit     ? theme.background
                : choice ? theme.target(game.signal_color())
                         : theme.signal);
        if (lit && choice) {
            const core::Field f = game.field();
            side_mark(c, theme.target_mark, f.w / 2, f.h / 2, std::min(f.w, f.h) / 2,
                      game.signal_color());
        }
        if (screen && game.cue_lit(now)) {
            // Подсказка (D-86): рамка по краю поля перед сигналом.
            const core::Field f = game.field();
            constexpr int kCueFrame = 12;
            c.fill_rect(0, 0, f.w, kCueFrame, theme.cue);
            c.fill_rect(0, f.h - kCueFrame, f.w, f.h, theme.cue);
            c.fill_rect(0, kCueFrame, kCueFrame, f.h - kCueFrame, theme.cue);
            c.fill_rect(f.w - kCueFrame, kCueFrame, f.w, f.h - kCueFrame, theme.cue);
        }
        if (!screen) {
            trail.render(c, theme);
            for (const core::Target& t : game.targets())
                render_target(c, theme, game, t, now);
        }
    }
    effects.render(c, theme, now);
    if (!hud) return;  // интерфейс замера выключен (D-45)

    const core::MeasureOptions& o = game.options();
    const core::Field f = game.field();
    render_hud(c, theme, f, hud_cells(game, fps, now));

    const core::Buttons colored = screen ? o.choice : o.buttons;
    if (!game.peek_stimulus() && o.action == core::Action::Click &&
        colored != core::Buttons::Left) {
        // Подсказка «какой цвет какой кнопкой» — с теми же метками стороны
        // (D-48, D-55); цели под ней не появляются; у выбора кнопки (D-84) —
        // так же.
        struct Slot {
            int x;  // центр кружка
            int label_w;
            const char* label;
        };
        constexpr std::array<Slot, 4> kSlots{{
            {26, 60, "ЛКМ"},
            {106, 64, "ПКМ"},
            {190, 24, "4"},
            {238, 24, "5"},
        }};
        const int colors = colored == core::Buttons::Four ? 4 : 2;
        c.fill_round_rect(10, 8, colors == 4 ? 268 : 190, 44, 8, 8, theme.overlay);
        constexpr int kHintR = 10;
        for (int i = 0; i < colors; ++i) {
            const Slot& s = kSlots.at(static_cast<std::size_t>(i));
            c.fill_circle(s.x, 26, kHintR, theme.target(i));
            side_mark(c, theme.target_mark, s.x, 26, kHintR, i);
            c.text_centered(s.x + 10, 15, s.x + 10 + s.label_w, 37, core::tr(s.label), kText,
                            theme.text);
        }
    }
    if (game.combo() >= 2) {
        c.fill_round_rect(f.w - 130, 10, f.w - 10, 40, 8, 8, theme.overlay);
        c.text_centered(f.w - 130, 10, f.w - 10, 40, core::trf("Серия x{}", game.combo()), kText,
                        game.combo() >= 10 ? theme.gold : theme.text);
    }
}

// Итог слева — параметры замера (D-38) и поле (D-52).
void render_params(Canvas& c, const core::Theme& theme, const core::MeasureOptions& o,
                   core::Field field) {
    constexpr int kP1 = core::kResultParamsX1;
    constexpr int kP2 = core::kResultParamsX2;
    int y = 150;
    c.text_centered(kP1, y, kP2, y + 20, core::tr("Параметры"), kText, theme.accent);
    y += 26;
    // Больше десяти строк с полем (цель со всеми опциями) — плотнее: иначе
    // «Поле» ложится на заголовок карты промахов под столбцом.
    const std::vector<std::string> lines = core::describe(o);
    const int step = lines.size() + 1 > 10 ? 20 : 22;
    for (const std::string& line : lines) {
        c.pair_centered(kP1, y, kP2, y + 20, line, kText, theme.label, theme.text);
        y += step;
    }
    c.pair_centered(kP1, y, kP2, y + 20, core::trf("Поле: {}×{}", field.w, field.h), kText,
                    theme.label, theme.text);
}

// Итог справа — меры, по одной на строку, рекорд и среднее за N набора.
void render_measures(Canvas& c, const core::Theme& theme, const core::Game& game,
                     const std::optional<core::RunFinished>& run, const core::Profile& profile) {
    const core::GameSummary s = game.summary();
    const core::MeasureOptions& o = s.options;
    // Строка не шире столбца.
    constexpr int kM1 = core::kResultMeasuresX1;
    constexpr int kM2 = core::kResultMeasuresX2;
    int y = 150;
    c.text_centered(kM1, y, kM2, y + 20, core::tr("Результат"), kText, theme.accent);
    y += 26;
    // Подпись — приглушённо, значение — ярко (D-43).
    const auto row = [&](const std::string& text, std::optional<core::Rgba> value = {}) {
        c.pair_centered(kM1, y, kM2, y + 20, text, kText, theme.label, value.value_or(theme.text));
        y += 22;
    };
    // Реакция — чистая (D-75); что вычтено — приглушённо, по строке.
    const auto deduction = [&](bool with_measured) {
        if (!core::deducted(s)) {
            row(std::string(core::tr("Без вычета задержек оборудования")), theme.text_dim);
            return;
        }
        if (with_measured)
            row(core::trf("Измерено (медиана): {:.0f} мс", s.median_reaction_ms), theme.text_dim);
        // У звука вычет — вывод тона (D-85), у остальных — вывод кадра.
        if (s.display_hits > 0)
            row(core::trf(o.stimulus == core::Stimulus::Sound ? "Вывод звука: −{} мс"
                                                              : "Вывод кадра: −{} мс",
                          one_decimal(s.display_ms)),
                theme.text_dim);
        if (s.input_ms > 0.0)
            row(core::trf("Опрос мыши: −{} мс", one_decimal(s.input_ms)), theme.text_dim);
        // Поправка набора оборудования игрока (D-89).
        if (s.correction_ms > 0.0)
            row(core::trf("Поправка: −{} мс", one_decimal(s.correction_ms)), theme.text_dim);
    };
    if (o.stimulus == core::Stimulus::Target && o.action == core::Action::Hover) {
        row(core::trf("Очки: {}", s.score));
        row(core::trf("Засчитано целей: {}", s.tracked));
        row(core::trf("Пропущено целей: {}", s.expired));
    } else if (game.strafe()) {
        // Стрейф (D-103): средняя доля удержания за заходы, возврат после
        // разворота — медиана.
        row(s.tracked + s.expired > 0 ? core::trf("Удержание: {} %", one_decimal(s.hold_pct))
                                      : std::string(core::tr("Удержание: —")));
        row(s.return_ms > 0.0 ? core::trf("Возврат после разворота: {:.0f} мс", s.return_ms)
                              : std::string(core::tr("Возврат после разворота: —")));
        row(core::trf("Засчитано противников: {}", s.tracked));
        row(core::trf("Пропущено противников: {}", s.expired));
        row(core::trf("Очки: {}", s.score));
        row(core::trf("Лучшая серия: x{}", s.max_combo));
    } else if (game.peek_stimulus()) {
        // Волна (D-103): время на противника — у первого от показа волны, у
        // следующих — от предыдущего попадания.
        if (o.wave) {
            row(core::trf("На противника (медиана): {:.0f} мс", s.median_net_ms));
            row(core::trf("На противника (среднее): {:.0f} мс", s.avg_net_ms));
        } else {
            row(core::trf("Медиана реакции: {:.0f} мс", s.median_net_ms));
            row(core::trf("Средняя реакция: {:.0f} мс", s.avg_net_ms));
        }
        deduction(true);
        row(core::trf("Попаданий: {}, промахов: {}", s.hits, s.misses));
        row(core::trf("Точность: {}%", one_decimal(s.accuracy)));
        row(core::trf("Точность попадания: {}%", one_decimal(s.precision)));
        row(core::trf("Пропущено противников: {}", s.expired));
        // Префайр (D-67) и признаки (D-86): средний угол от прицела до
        // головы в кадре показа; ложные признаки и выстрелы после них — из
        // числа промахов.
        if (o.prefire || o.cue) {
            const std::optional<double> aim = game.aim_angle();
            row(aim ? core::trf("Угол наводки: {:.1f}°", *aim)
                    : std::string(core::tr("Угол наводки: —")));
        }
        if (o.cue)
            row(core::trf("Ложных признаков: {}, выстрелов: {}", s.cue_false, s.cue_false_clicks));
    } else if (game.signal_stimulus()) {
        row(core::trf("Медиана реакции: {:.0f} мс", s.median_net_ms));
        row(core::trf("Средняя реакция: {:.0f} мс", s.avg_net_ms));
        deduction(true);
        row(core::trf("Реакций: {}", s.hits));
        row(core::trf("Фальстартов: {}", s.misses - s.choice_errors));
        if (o.choice != core::Buttons::Left) {
            // Выбор кнопки (D-84): ошибки и время решения против простой
            // реакции с теми же опциями.
            row(core::trf("Ошибок выбора: {}", s.choice_errors));
            const std::optional<double> decision = core::decision_ms(profile.runs, s);
            row(decision ? core::trf("Решение: {:+.0f} мс", *decision)
                         : std::string(core::tr("Решение: —")));
        }
        // Пустые пробы (D-83) и ложные подсказки (D-86): щелчки в них — из
        // числа фальстартов.
        if (o.catch_trials)
            row(core::trf("Пустых проб: {}, щелчков в них: {}", s.catch_trials, s.catch_clicks));
        if (o.cue)
            row(core::trf("Ложных подсказок: {}, щелчков: {}", s.cue_false, s.cue_false_clicks));
    } else {
        row(core::trf("Очки: {}", s.score));
        row(core::trf("Точность: {}%", one_decimal(s.accuracy)));
        row(core::trf("Точность попадания: {}%", one_decimal(s.precision)));
        row(core::trf("Реакция средняя: {:.0f} мс", s.avg_net_ms));
        row(core::trf("Реакция медиана: {:.0f} мс", s.median_net_ms));
        deduction(false);
        row(core::trf("Попаданий: {}, промахов: {}", s.hits, s.misses));
        row(core::trf("Пропущено целей: {}", s.expired));
        row(core::trf("Лучшая серия: x{}", s.max_combo));
    }
    row(core::trf("Длительность: {:.1f} с", s.duration_ms / 1000.0));

    // Рекорд и среднее за N набора.
    const core::ComboStats st = core::combo_stats(profile.runs, o, profile.settings.average_runs);
    const auto primary = [&](double v) { return primary_text(o, v); };
    y += 10;
    if (run && run->new_best) {
        c.text_centered(kM1, y, kM2, y + 24, core::tr("Новый рекорд сценария!"), kTextBold,
                        theme.gold);
        y += 30;
    }
    if (st.best)
        row(core::trf("Рекорд сценария: {}",
                      primary(core::primary_value(profile.runs.at(*st.best).summary))),
            theme.gold);
    if (st.average.runs > 0)
        row(core::trf("Среднее за {}: {}", st.average.runs,
                      st.average.primary ? primary(*st.average.primary) : std::string("—")),
            theme.gold);
}

// Кнопки итога (D-46): до kResultButtonsDelay — бледные, под курсором —
// с обводкой.
void render_result_buttons(Canvas& c, const core::Theme& theme, const core::Flow& flow,
                           core::Vec2 mouse, core::Nanoseconds now) {
    const bool active = now >= flow.result_shown_at() + core::kResultButtonsDelay;
    const bool with_replay = flow.replay_offered();
    // Итог этапа составного сценария (D-97): «Дальше» — главная.
    const bool staged = flow.scenario() != nullptr;
    struct Button {
        core::ResultButton id;
        std::string_view text;
        core::Rgba fill;
    };
    const std::array<Button, 4> buttons{
        {{core::ResultButton::Next,
          core::tr(staged && flow.scenario()->next() == core::ScenarioRun::Next::Repeat ? "Повтор"
                                                                                        : "Дальше"),
          theme.good},
         {core::ResultButton::Again, core::tr("Ещё раз"), staged ? theme.control : theme.good},
         {core::ResultButton::Menu, core::tr("В меню"), theme.control},
         // Четыре кнопки — уже: у реплея — только знак.
         {core::ResultButton::Replay, staged && with_replay ? "▶" : core::tr("▶ Реплей"),
          theme.control}}};
    for (const Button& b : buttons) {
        if (b.id == core::ResultButton::Replay && !with_replay) continue;
        if (b.id == core::ResultButton::Next && !staged) continue;
        const core::Rect r = core::result_button(b.id, with_replay, staged);
        c.fill_round_rect(r, 8, 8, active ? b.fill : faded(b.fill, 0.4));
        if (active && r.contains(mouse))
            c.stroke_round_rect(r, 8, 8, {.color = theme.text, .width = 2});
        c.text_centered(r, b.text, kTextBold, active ? theme.text : faded(theme.text, 0.5));
    }
    const int y = core::kResultButtonsY + core::kResultButtonH + 6;
    // У этапа подсказка длиннее — во всю ширину: карта промахов выше.
    c.text_centered(staged ? core::kResultParamsX1 : core::kResultMeasuresX1, y,
                    core::kResultMeasuresX2, y + 22,
                    core::tr(staged ? "Space — дальше, R — сначала, M — в меню"
                                    : "Space или M — в меню, R — заново"),
                    kText, theme.text_dim);
}

void render_game_over(Canvas& c, const core::Theme& theme, const core::Game& game,
                      const core::Flow& flow, const core::Profile& profile, core::Vec2 mouse,
                      core::Nanoseconds now) {
    c.clear(theme.background);
    const core::MeasureOptions& o = game.options();
    std::string_view title = "ЗАМЕР ОКОНЧЕН";
    switch (game.end_reason()) {
        case core::EndReason::Bomb: title = "ПОДРЫВ!"; break;
        case core::EndReason::Time: title = "ВРЕМЯ ВЫШЛО"; break;
        case core::EndReason::Lives: title = "ЖИЗНИ КОНЧИЛИСЬ"; break;
        case core::EndReason::None:
        case core::EndReason::GaveUp:
        case core::EndReason::ToMenu: break;
    }
    // Верх окна (20–60) — место уведомлений: заголовок ниже.
    c.text_centered(0, 60, kW, 114, core::tr(title), kHeadline, theme.text);
    c.text_centered(0, 112, kW, 132, core::run_title(profile.scenarios, o), kText, theme.text_dim);
    if (const core::ScenarioRun* run = flow.scenario()) {
        const bool passed = run->last().value_or(core::StageResult{}).passed();
        c.text_centered(20, 130, kW - 20, 150, fit_text(c, stage_status(*run), kW - 40), kText,
                        passed ? theme.good : theme.warn);
    }

    render_params(c, theme, o, game.field());
    render_measures(c, theme, game, flow.last_run(), profile);
    if (!game.signal_stimulus() && !game.peek_stimulus()) render_heatmap(c, theme, game);
    render_result_buttons(c, theme, flow, mouse, now);
}

void render_scenario_over(Canvas& c, const core::Theme& theme, const core::ScenarioRun& run,
                          const core::ScenarioTotal& total, bool new_record,
                          const core::Profile& profile, const core::Flow& flow, core::Vec2 mouse,
                          core::Nanoseconds now) {
    c.clear(theme.background);
    c.text_centered(0, 60, kW, 114,
                    core::tr(total.passed ? "СЦЕНАРИЙ ПРОЙДЕН" : "СЦЕНАРИЙ НЕ ПРОЙДЕН"), kHeadline,
                    total.passed ? theme.good : theme.warn);
    const auto played = std::ranges::find_if(
        profile.scenarios, [&](const core::Scenario& s) { return s.id == total.scenario; });
    const std::string name = played != profile.scenarios.end()
                                 ? core::scenario_title(*played)
                                 : std::string(core::tr(core::kCustomScenarioName));
    c.text_centered(0, 112, kW, 132, name, kText, theme.text_dim);
    // Этапы слева: последняя попытка каждого — её мера и точность; до
    // какого не дошли — бледно.
    constexpr int kP1 = core::kResultParamsX1;
    constexpr int kP2 = core::kResultParamsX2;
    c.text_centered(kP1, 150, kP2, 170, core::tr("Этапы"), kText, theme.accent);
    const std::vector<core::StageRun>& runs = run.runs();
    for (int st = 0; st < run.stages(); ++st) {
        const int y = 176 + st * 24;
        const core::StageRun* last = nullptr;
        int attempts = 0;
        for (const core::StageRun& r : runs) {
            if (r.stage != st) continue;
            last = &r;
            ++attempts;
        }
        const core::Stage& stage = run.plan().at(static_cast<std::size_t>(st));
        const core::MeasureOptions& kind_of =
            last != nullptr ? last->run.summary.options : stage.variants.front();
        const std::string_view kind =
            core::tr(core::kPresets.at(static_cast<std::size_t>(core::preset_like(kind_of))).name);
        std::string line;
        core::Rgba color = theme.text_dim;
        if (last == nullptr) {
            line = core::trf("{}. {}: не дошли", st + 1, kind);
        } else {
            const core::GameSummary& s = last->run.summary;
            const std::string median =
                s.hits > 0 ? core::trf("{:.0f} мс", s.median_net_ms) : std::string("—");
            line = core::trf("{}. {}: {}, {:.0f} %", st + 1, kind, median, s.accuracy);
            if (attempts > 1) line += core::trf(" · попыток: {}", attempts);
            color = last->result.passed() ? theme.good : theme.warn;
        }
        c.text_centered(kP1, y, kP2, y + 20, fit_text(c, line, kP2 - kP1), kText, color);
    }
    // Итог справа: главная мера, точность, этапы, замеры, время, рекорд.
    constexpr int kM1 = core::kResultMeasuresX1;
    constexpr int kM2 = core::kResultMeasuresX2;
    c.text_centered(kM1, 150, kM2, 170, core::tr("Итог"), kText, theme.accent);
    const std::vector<std::string> lines{
        core::trf("Медиана реакции: {}", total.median_net_ms
                                             ? core::trf("{:.0f} мс", *total.median_net_ms)
                                             : std::string("—")),
        core::trf("Точность: {:.1f}%", total.accuracy),
        core::trf("Этапов пройдено: {} из {}", total.stages_passed, total.stages),
        core::trf("Замеров: {}", total.runs),
        core::trf("Время замеров: {:.1f} с", total.play_ms / 1000.0)};
    int y = 176;
    for (const std::string& line : lines) {
        c.text_centered(kM1, y, kM2, y + 20, line, kText, theme.text);
        y += 22;
    }
    y += 12;
    if (core::has_adaptation(run.plan())) {
        // «Усложнять» (D-100): вместо рекорда сценария — ступени этапов.
        for (int st = 0; st < run.stages(); ++st) {
            const core::Stage& stage = run.plan().at(static_cast<std::size_t>(st));
            if (!stage.adapt.active()) continue;
            const core::AdaptState& a = run.adapt().at(static_cast<std::size_t>(st));
            c.text_centered(kM1, y, kM2, y + 20,
                            core::trf("Этап {}: ступень {} из {} · лучшая {}", st + 1, a.step,
                                      stage.adapt.steps, a.best),
                            kTextBold, theme.gold);
            y += 22;
        }
        y -= 22;
    } else {
        const std::optional<std::size_t> best =
            core::scenario_record(profile.scenario_runs, total.key);
        std::string record(core::tr("Рекорда сценария пока нет"));
        if (new_record)
            record = std::string(core::tr("Новый рекорд сценария!"));
        else if (best)
            record = core::trf("Рекорд сценария: {:.0f} мс",
                               profile.scenario_runs.at(*best).median_net_ms.value_or(0.0));
        c.text_centered(kM1, y, kM2, y + 20, record, kTextBold, theme.gold);
    }
    const core::ScenarioCounts counts = core::scenario_counts(profile.scenario_runs, total.key);
    c.text_centered(kM1, y + 24, kM2, y + 44,
                    core::trf("Пройден: {} из {}", counts.passed, counts.runs), kText,
                    theme.text_dim);
    // Кнопки — как у итога замера, без «Дальше» и реплея.
    const bool active = now >= flow.result_shown_at() + core::kResultButtonsDelay;
    for (const auto& [id, text, fill] :
         {std::tuple{core::ResultButton::Again, core::tr("Ещё раз"), theme.good},
          std::tuple{core::ResultButton::Menu, core::tr("В меню"), theme.control}}) {
        const core::Rect r = core::result_button(id, false);
        c.fill_round_rect(r, 8, 8, active ? fill : faded(fill, 0.4));
        if (active && r.contains(mouse))
            c.stroke_round_rect(r, 8, 8, {.color = theme.text, .width = 2});
        c.text_centered(r, text, kTextBold, active ? theme.text : faded(theme.text, 0.5));
    }
    const int hint = core::kResultButtonsY + core::kResultButtonH + 6;
    c.text_centered(kM1, hint, kM2, hint + 22, core::tr("Space или M — в меню, R — заново"), kText,
                    theme.text_dim);
}

void render_replay(Canvas& c, const core::Theme& theme, const core::ReplayPlayer& replay,
                   std::string_view title, core::Screen back, Effects& effects,
                   const CursorTrail& trail, int fps, core::Nanoseconds now,
                   core::TextureSet textures) {
    const core::Game& game = replay.game();
    render_game(c, theme, game, effects, trail, fps, now, true, textures);
    // Курсор игрока из записи: кольцо с крестом — свой курсор зрителя другой.
    // У 3D курсора нет: «курсор» записи — взгляд, сцена уже в нём (D-58).
    if (!game.peek_stimulus()) {
        const int x = round_int(replay.cursor().x);
        const int y = round_int(replay.cursor().y);
        const Pen pen{.color = theme.text, .width = 2};
        c.stroke_circle(x, y, 8, pen);
        c.line(x - 14, y, x - 4, y, pen);
        c.line(x + 4, y, x + 14, y, pen);
        c.line(x, y - 14, x, y - 4, pen);
        c.line(x, y + 4, x, y + 14, pen);
    }
    // Плашка сверху: что проигрывается и как выйти.
    const core::RunRecord& run = replay.replay().run;
    const core::LocalTime& w = run.when;
    const bool finished = replay.done() && game.over();
    // Плашка — посередине поля реплея, ширина — как у окна 800 (D-52).
    const int x1 = (game.field().w - kW) / 2 + 200;
    const int x2 = (game.field().w + kW) / 2 - 140;
    c.fill_round_rect(x1, 6, x2, 56, 8, 8, theme.overlay);
    c.text_centered(x1, 8, x2, 30,
                    core::trf("РЕПЛЕЙ · {} · {:02}.{:02}.{:04} {:02}:{:02}", title, w.day, w.month,
                              w.year, w.hour, w.minute),
                    kText, theme.good);
    const std::string_view exit =
        core::tr(back == core::Screen::GameOver ? "Esc, Space или M — к итогу"
                                                : "Esc, Space или M — в меню");
    c.text_centered(x1, 31, x2, 53,
                    finished ? core::trf("Реплей окончен · {}", exit) : std::string(exit), kText,
                    theme.text_dim);
}

}  // namespace aim::app
