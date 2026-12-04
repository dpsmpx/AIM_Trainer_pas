// Все экраны программы в тестах (AUD-49): обход с заданными часами и
// случайными числами — туториал, пункты меню, панели, конструктор, каждый
// набор (отсчёт, замер, итог), реплей с итога и со страницы сценария,
// уведомление, меню без эффектов — на рендере software без экрана, обоими
// шрифтами (D-43). Каждая надпись помещается в свою рамку; каждый экран
// рисуется — ASan и UBSan видят отрисовку целиком.
//
// С AIM_SNAPSHOT_DIR кадры обхода — BMP в эту папку: сверка до и после
// правки отрисовки (tools/helpers/snapshots.sh).

#include "app/screens.h"

#include <SDL3/SDL.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "app/player_files.h"
#include "app/text.h"
#include "app/view.h"
#include "core/edit_menu.h"
#include "core/flow.h"
#include "core/help.h"
#include "core/lang.h"
#include "core/layout.h"
#include "core/menu.h"
#include "core/profile.h"
#include "core/random.h"
#include "core/screen.h"
#include "platform/sound.h"
#include "platform/storage.h"

namespace aim::app {
namespace {

using core::Nanoseconds;
using core::Vec2;

constexpr Nanoseconds kFrame = core::ms(16);
constexpr core::LocalTime kWhen{.year = 2026, .month = 10, .day = 17, .hour = 12, .minute = 0};

Vec2 center(const core::Rect& r) {
    return {(r.x1 + r.x2) / 2.0, (r.y1 + r.y2) / 2.0};
}

// Кадр записи для шкалы «По видео…» (D-99) вместо ffmpeg: BMP 320×180,
// 24 бита — небо, стена с проёмом и противник в нём.
std::string scene_bmp() {
    constexpr int kW = 320;
    constexpr int kH = 180;
    constexpr int kRow = kW * 3;  // кратно 4: без выравнивания строк
    constexpr int kData = kRow * kH;
    std::string out(54, '\0');
    const auto put = [&out](std::size_t at, std::uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i)
            out[at + static_cast<std::size_t>(i)] = static_cast<char>(v >> (8 * i) & 0xFFU);
    };
    out[0] = 'B';
    out[1] = 'M';
    put(2, 54 + kData, 4);
    put(10, 54, 4);
    put(14, 40, 4);
    put(18, kW, 4);
    put(22, kH, 4);
    put(26, 1, 2);
    put(28, 24, 2);
    put(34, kData, 4);
    out.reserve(out.size() + kData);
    // Строки — снизу вверх, цвет — B, G, R.
    for (int y = kH - 1; y >= 0; --y) {
        for (int x = 0; x < kW; ++x) {
            std::uint32_t rgb = y < 60 ? 0x87A9C8U : 0x8C8578U;              // небо, стена
            if (x >= 130 && x < 190 && y >= 50) rgb = 0x2A2622U;             // проём
            if (x >= 150 && x < 172 && y >= 80 && y < 170) rgb = 0xC8642DU;  // противник
            out += static_cast<char>(rgb & 0xFFU);
            out += static_cast<char>(rgb >> 8U & 0xFFU);
            out += static_cast<char>(rgb >> 16U & 0xFFU);
        }
    }
    return out;
}

// Окно без экрана и программный рендер — как app_offscreen_frames
// (tests/CMakeLists.txt); звук — драйвер dummy. Окно шириной width — 800×600
// в масштабе width / 800 (D-50).
class Sdl {
public:
    explicit Sdl(int width) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
        SDL_SetHint(SDL_HINT_RENDER_DRIVER, "software");
        SDL_SetHint(SDL_HINT_FRAMEBUFFER_ACCELERATION, "0");
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
        ok_ = SDL_Init(SDL_INIT_VIDEO) &&
              SDL_CreateWindowAndRenderer("screens_test", width,
                                          width * core::kWindowHeight / core::kWindowWidth, 0,
                                          &window_, &renderer_);
        if (ok_) SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
    }
    ~Sdl() {
        if (renderer_ != nullptr) SDL_DestroyRenderer(renderer_);
        if (window_ != nullptr) SDL_DestroyWindow(window_);
        SDL_Quit();
    }
    Sdl(const Sdl&) = delete;
    Sdl& operator=(const Sdl&) = delete;

    [[nodiscard]] bool ok() const { return ok_; }
    [[nodiscard]] SDL_Window* window() const { return window_; }
    [[nodiscard]] SDL_Renderer* renderer() const { return renderer_; }

private:
    bool ok_ = false;
    SDL_Window* window_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
};

// Программа без главного цикла: кадры — по команде теста, время — своё.
// Строки меню въезжают каскадом (core::menu_row_entry): последняя — через
// 80 мс на строку и 400 мс.
constexpr Nanoseconds kMenuSettled = core::ms(80 * core::kMenuRows + 400);

class Tour {
public:
    Tour(Sdl& sdl, Text& text, const std::string& dir, std::string run)
        : files_(platform::Storage(dir)),
          profile_(load(files_)),
          menu_(profile_, files_.profile_number(), !profile_.tutorial_seen),
          flow_(profile_, rng_, menu_, core::engine_random, [] { return kWhen; }),
          screens_(sdl.window(), sdl.renderer(), text, profile_, files_, rng_, menu_, sound_),
          renderer_(sdl.renderer()),
          run_(std::move(run)) {
        if (const char* out = std::getenv("AIM_SNAPSHOT_DIR")) snapshots_ = out;
        screens_.check_text(true);
        screens_.start(now_);
        // Вычет задержек (D-75) — как на Windows: опрос 1000 Гц, вывод кадра
        // каждого кадра — в следующем; итог — со строками вычета.
        flow_.set_input_delay(core::polling_delay(core::ms(1)));
    }

    /// Кадр через dt: ввод, логика, отрисовка (draw — рисовать ли), показ.
    void frame(Nanoseconds dt = kFrame, bool draw = true) {
        now_ += dt;
        screens_.before_input(flow_, mouse_, false, now_);
        flow_.input(inputs_, now_);
        inputs_.clear();
        flow_.update(now_, mouse_, walk_);
        // Замер на звук (D-85): тон — в кадре, где пора, забран — через 5 мс,
        // как у программы (App::frame).
        if (flow_.tone_due()) {
            flow_.tone_played(now_);
            flow_.tone_output(now_, now_ + core::ms(5));
        }
        screens_.after_update(flow_, mouse_, now_);
        // Замер здоровья окончен — сессия в файл, как у программы
        // (App::track_budget).
        if (std::optional<core::HealthSession> s = flow_.take_health())
            screens_.health_finished(std::move(*s));
        if (draw) screens_.render(flow_, mouse_, 60, now_);
        flow_.frame_presented(now_, now_ + core::ms(1));
        if (presented_)
            flow_.frame_displayed(now_, {.presented_at = *presented_,
                                         .out_at = *presented_ + core::ms(4),
                                         .scan = {.vblank = core::ms(1'000),
                                                  .period = kFrame,
                                                  .total_rows = 1125,
                                                  .active_rows = 1080}});
        presented_ = now_ + core::ms(1);
    }
    void click(Vec2 p, core::MouseButton b = core::MouseButton::Left) {
        mouse_ = p;
        inputs_.emplace_back(core::ClickInput{.button = b, .position = p, .time = now_ + 1});
        frame();
    }
    void key(core::Key k) {
        inputs_.emplace_back(core::KeyInput{.key = k, .time = now_ + 1});
        frame();
    }
    /// Клавиша с Ctrl: буква правки (Shortcut) или k.
    void ctrl_key(core::Key k, char letter = 0) {
        inputs_.emplace_back(core::KeyInput{
            .key = k, .time = now_ + 1, .letter = letter, .shift = false, .ctrl = true});
        frame();
    }
    /// Колёсико: notches > 0 — от себя.
    void wheel(float notches) {
        inputs_.emplace_back(core::WheelInput{.y = notches, .time = now_ + 1});
        frame();
    }
    /// Набранный текст: имя сценария в редакторе (D-65).
    void type(const std::string& text) {
        inputs_.emplace_back(core::TextInput{.text = text, .time = now_ + 1});
        frame();
    }
    void move(Vec2 p) {
        mouse_ = p;
        frame();
    }
    void wait(Nanoseconds d) {
        for (Nanoseconds t = 0; t < d; t += kFrame)
            frame(kFrame, false);
        frame(0);
    }
    /// Кадр — в снимки; пустой кадр (одним цветом) — провал.
    void shot(const std::string& name) {
        SDL_Surface* s = SDL_RenderReadPixels(renderer_, nullptr);
        ASSERT_NE(s, nullptr) << SDL_GetError();
        EXPECT_FALSE(single_color(s)) << name << ": кадр одним цветом";
        if (!snapshots_.empty()) {
            const std::string path =
                std::format("{}/{}_{:02}_{}.bmp", snapshots_, run_, ++shots_, name);
            EXPECT_TRUE(SDL_SaveBMP(s, path.c_str())) << SDL_GetError();
        }
        SDL_DestroySurface(s);
    }

    /// Замер ботом на время d: щелчки по цели (кнопкой её цвета, в стороне
    /// от центра), наведение, щелчки после смены цвета окна и один
    /// фальстарт.
    void play(Nanoseconds d) {
        bool false_start = false;
        for (Nanoseconds t = 0; t < d && flow_.screen() == core::Screen::Game; t += kFrame) {
            const core::Game& g = *flow_.game();
            if (g.peek_stimulus()) {
                // 3D (D-58, D-61): «курсор» — взгляд на голову вышедшего
                // противника, выстрел — раз в 240 мс, когда он показан; первые
                // полсекунды бот идёт вперёд и прыгает (D-60, D-68), потом
                // полсекунды сидит.
                bool shown = false;
                for (const core::Game::Enemy3D& e : g.enemies()) {
                    if (!e.peek.present(now_)) continue;
                    const core::View v =
                        core::view_at(core::head_center(e.peek.enemy_at(now_)), g.spot());
                    mouse_ = {v.yaw, v.pitch};
                    shown = e.shown.has_value();
                    break;
                }
                walk_ = t < core::ms(500)    ? core::kWalkForward | core::kWalkJump
                        : t < core::ms(1000) ? core::kWalkCrouch
                                             : 0;
                if (shown && t % core::ms(240) < kFrame)
                    inputs_.emplace_back(core::ClickInput{.position = mouse_, .time = now_});
                frame(kFrame, t % (kFrame * 6) == 0);
                continue;
            }
            if (g.signal_stimulus()) {
                if (!false_start) {
                    false_start = true;
                    inputs_.emplace_back(core::ClickInput{.position = {400, 300}, .time = now_});
                } else if (g.signal_lit(now_) && t % core::ms(320) < kFrame) {
                    inputs_.emplace_back(core::ClickInput{.position = {400, 300}, .time = now_});
                }
                frame(kFrame, false);
                continue;
            }
            // Целей бывает несколько (D-56): бот берёт первую подходящую.
            for (const core::Target& target : g.targets()) {
                const double r = target.radius_at(now_);
                const Vec2 c = target.center();
                if (g.options().action == core::Action::Hover) {
                    if (r <= 0) continue;
                    mouse_ = c;
                } else if (!target.is_bomb() && r > 8 && target.shown_at() &&
                           t % core::ms(240) < kFrame) {
                    const core::MouseButton button = core::button_of_color(target.color());
                    mouse_ = {c.x + r * 0.4, c.y};
                    inputs_.emplace_back(
                        core::ClickInput{.button = button, .position = mouse_, .time = now_});
                } else {
                    continue;
                }
                break;
            }
            frame(kFrame, t % (kFrame * 6) == 0);
        }
        frame();
    }

    core::Profile& profile() { return profile_; }
    core::Flow& flow() { return flow_; }
    [[nodiscard]] const core::Menu& menu() const { return menu_; }
    core::Menu& menu() { return menu_; }
    [[nodiscard]] Nanoseconds now() const { return now_; }
    Screens& screens() { return screens_; }
    PlayerFiles& files() { return files_; }

private:
    static core::Profile load(PlayerFiles& files) {
        std::vector<std::string> messages;
        return files.load(messages);
    }
    static bool single_color(SDL_Surface* s) {
        Uint8 r0 = 0, g0 = 0, b0 = 0, a0 = 0;
        SDL_ReadSurfacePixel(s, 0, 0, &r0, &g0, &b0, &a0);
        for (int y = 0; y < s->h; y += 7) {
            for (int x = 0; x < s->w; x += 7) {
                Uint8 r = 0, g = 0, b = 0, a = 0;
                SDL_ReadSurfacePixel(s, x, y, &r, &g, &b, &a);
                if (r != r0 || g != g0 || b != b0) return false;
            }
        }
        return true;
    }

    PlayerFiles files_;
    core::EngineRandom rng_{20261017};
    core::Profile profile_;
    core::Menu menu_;
    core::Flow flow_;
    platform::Sound sound_;
    Screens screens_;
    SDL_Renderer* renderer_;
    std::string run_;
    Nanoseconds now_ = core::ms(1'000);
    Vec2 mouse_{700, 560};
    std::uint8_t walk_ = 0;  // клавиши хода 3D (D-60)
    std::optional<Nanoseconds> presented_;  // прошлый показ: его вывод — в следующем кадре
    std::vector<core::Input> inputs_;
    std::string snapshots_;
    int shots_ = 0;
};

// Сессии «Здоровья» за 70 дней по вечерам: норма около 250 мс, медиана
// растёт на 0,2 мс в день, три последних дня — на 60 мс медленнее и с
// провалами: вердикт, тренд и совет врачу на экране.
std::vector<core::HealthSession> health_history() {
    std::vector<core::HealthSession> out;
    for (int d = 0; d <= 70; ++d) {
        core::HealthSession s;
        const int month_day = d < 30 ? d + 1 : d < 61 ? d - 29 : d - 60;
        s.when = {.year = 2026,
                  .month = d < 30   ? 8
                           : d < 61 ? 9
                                    : 10,
                  .day = month_day,
                  .hour = 20};
        s.complete = true;
        const bool late = d >= 68;
        for (int i = 0; i < 60; ++i) {
            const double rt = late && i < 6
                                  ? 400.0
                                  : 250.0 + 0.2 * d + (late ? 60.0 : 0.0) + ((i * 37) % 50) - 25.0;
            s.probes.push_back({.reaction_ms = rt, .net_ms = rt});
        }
        out.push_back(std::move(s));
    }
    return out;
}

// Шрифт (0 — Condensed, 1 — Mono), ширина окна и язык: 800 — без масштаба,
// 1000 — масштаб Windows 125 % (меню и поле 800×600 в масштабе), 1200 — меню
// при масштабе 150 % и поле замера во всё окно, 1200×900 (D-42, D-50, D-52);
// на английском — ещё и ни одной надписи с кириллицей (D-54).
using Run = std::tuple<int, int, core::Lang>;
constexpr int kBigWindow = 1200;

std::string run_name(const Run& run) {
    const auto [font, width, language] = run;
    std::string name = font == 1 ? "mono" : "condensed";
    if (width != core::kWindowWidth) name += std::format("_{}", width);
    if (language == core::Lang::En) name += "_en";
    return name;
}

// Язык теста — и обратно русский: язык один на программу.
class LangScope {
public:
    explicit LangScope(core::Lang language) { core::set_lang(language); }
    ~LangScope() { core::set_lang(core::Lang::Ru); }
    LangScope(const LangScope&) = delete;
    LangScope& operator=(const LangScope&) = delete;
};

class ScreensTest : public ::testing::TestWithParam<Run> {};

TEST_P(ScreensTest, EveryScreenDrawsAndTextFits) {
    const auto [font, width, language] = GetParam();
    const LangScope lang_scope(language);
    Sdl sdl(width);
    ASSERT_TRUE(sdl.ok()) << SDL_GetError();
    std::string problem;
    std::unique_ptr<Text> text = Text::open(sdl.renderer(), problem);
    ASSERT_NE(text, nullptr) << problem;
    fit_view(sdl.renderer(), *text);
    const std::string run = run_name(GetParam());
    const std::string dir = std::format("screens_test_{}/", run);
    std::filesystem::remove_all(dir);
    ASSERT_TRUE(SDL_CreateDirectory(dir.c_str()));
    {
        Tour tour(sdl, *text, dir, run);
        tour.profile().settings.font = font;
        if (width == kBigWindow) tour.flow().set_field(core::field_of(width, width * 3 / 4, 1.0));
        // Список, как у прежних встроенных, до «Конструктора» (D-109): свои
        // копии встроенных («Копировать к себе») закреплены по порядку, за
        // ними — предустановленная «Классика», без «✎»; выбрана копия
        // «Классики». Метки копий сняты: фильтр по метке ниже — только у
        // «Флика».
        {
            core::Profile& p = tour.profile();
            p.pinned.clear();
            for (int i = 0; i < core::kPresetCount; ++i) {
                core::pin(p, core::copy_preset(p, i));
                p.scenarios.back().about.tags.clear();
            }
            core::pin(p, core::preset_id(1));
            p.selected = 1;
            tour.menu().set_profile_number(tour.files().profile_number());
        }

        // Туториал первого запуска: четыре шага щелчком.
        for (int step = 1; step <= core::kTutorialSteps; ++step) {
            tour.frame();
            tour.shot(std::format("tutorial_{}", step));
            tour.click({400, 300});
        }
        tour.wait(kMenuSettled);  // кнопки меню на месте
        // Строки закреплённых (D-65, D-113) — щелчком: он выбирает (D-70);
        // строки уже на месте.
        const auto row_at = [](int i) { return center(core::menu_row(i, core::ms(10'000))); };
        // Строка сценария i на виду: список — к началу, затем вниз до неё
        // (D-65; встроенных с волной D-103 больше, чем строк сразу); видимый
        // номер строки.
        const auto shown_at = [&](int i) {
            tour.key(core::Key::PageUp);
            tour.key(core::Key::PageUp);
            while (i - tour.menu().list_scroll() >= core::kMenuRows)
                tour.key(core::Key::Down);
            return i - tour.menu().list_scroll();
        };
        const int rows = tour.menu().pins();
        for (int i = 0; i < rows; ++i) {
            tour.click(row_at(shown_at(i)));
            ASSERT_EQ(tour.menu().selected(), i);
            tour.shot(std::format("menu_item_{}", i));
        }
        // Наведение только подсвечивает строку.
        tour.move(row_at(3));
        ASSERT_EQ(tour.menu().selected(), rows - 1);
        tour.shot("menu_hover");
        // Правой кнопкой по строке — её меню (D-109); Esc — закрыть.
        tour.click(row_at(shown_at(2)), core::MouseButton::Right);
        ASSERT_TRUE(tour.menu().row_menu().has_value());
        tour.shot("menu_row_menu");
        tour.key(core::Key::Escape);
        ASSERT_FALSE(tour.menu().row_menu().has_value());
        // Фильтр списка (D-102): по сложности — подходящие сценарии с меткой
        // сложности; по метке игрока — его описание под списком вместо
        // описания из опций, длинное — с «…»; «Все» — как было.
        {
            const bool en = language == core::Lang::En;
            core::Scenario& flick = tour.profile().scenarios.at(4);
            const core::ScenarioAbout about = flick.about;
            flick.about.tags = {en ? "flick" : "флик", "CS2"};
            flick.about.author = "DP";
            flick.about.version = 3;
            flick.about.description =
                en ? "Flicks to small targets far from the crosshair: aim first, then speed. "
                     "Warm-up before ranked games; play it after the classic one and before "
                     "the duels, three times in a row, then rest for a minute or two."
                   : "Флики к мелким целям далеко от прицела: сперва точность, потом скорость. "
                     "Разминка перед рейтинговыми играми; играть после классики и перед "
                     "дуэлями, три раза подряд, потом отдых на минуту-другую.";
            tour.click(center(core::kMenuFilter));
            tour.click(center(core::kMenuFilter));
            ASSERT_EQ(tour.menu().list_filter().difficulty, core::Difficulty::Medium);
            tour.shot("menu_filter_medium");
            for (int i = 0; i < 3; ++i)
                tour.click(center(core::kMenuFilter));
            ASSERT_EQ(tour.menu().list_filter().kind, core::ListFilter::Kind::Tag);
            tour.click(row_at(0));
            ASSERT_EQ(tour.menu().selected(), 4);
            tour.shot("menu_filter_tag");
            // Страница — описание целиком, сложность, метки, версия, автор.
            tour.click(center(core::menu_row_page(0, core::ms(10'000))));
            ASSERT_EQ(tour.menu().panel(), core::Panel::Scenario);
            tour.shot("page_about");
            tour.key(core::Key::Escape);
            // По кругу — к «Все»: метки и у закреплённой «Классики».
            for (int i = 0; i < 20 && tour.menu().list_filter() != core::ListFilter{}; ++i)
                tour.click(center(core::kMenuFilter));
            ASSERT_EQ(tour.menu().list_filter(), core::ListFilter{});
            flick.about = about;
        }
        // Сценарий i — замер: невыбранный щелчок сперва выбирает.
        const auto start_row = [&](int i) {
            const int row = shown_at(i);
            if (tour.menu().selected() != i) tour.click(row_at(row));
            tour.click(row_at(row));
        };
        // Панели.
        const std::vector<std::pair<core::MiniButton, std::string>> panels{
            {core::MiniButton::Help, "help"},
            {core::MiniButton::Settings, "settings"},
            {core::MiniButton::Achievements, "awards"},
            {core::MiniButton::History, "history"},
            {core::MiniButton::Profile, "profiles"}};
        for (const auto& [button, name] : panels) {
            tour.click(center(core::mini_button(button)));
            tour.shot("panel_" + name);
            if (button == core::MiniButton::Help) {
                // Каждая страница: все строки справки — на снимках.
                for (int page = 1; (page - 1) * core::kHelpVisibleLines < core::kHelpMaxScroll;
                     ++page) {
                    tour.key(core::Key::PageDown);
                    tour.shot(std::format("panel_help_{}", page));
                }
            }
            tour.key(core::Key::Escape);
        }
        const bool en = language == core::Lang::En;
        // «Конструктор» (D-110): содержимое окна w; правка вкладки — как
        // окном (Studio::apply); кнопка b под окнами.
        const auto content = [&](core::DockWindow w) {
            const std::optional<core::Rect> r = tour.menu().studio().content_of(w);
            EXPECT_TRUE(r.has_value()) << static_cast<int>(w);
            return r.value_or(core::Rect{});
        };
        const auto edit = [&](const std::function<void(core::StudioState&)>& change) {
            core::StudioState s = tour.menu().studio().studio().state();
            change(s);
            EXPECT_TRUE(tour.menu().studio().studio().apply(std::move(s)));
            tour.frame();
        };
        const auto studio_button = [&](core::StudioButton b) {
            const core::StudioView v = tour.menu().studio().view();
            const auto it = std::ranges::find(v.buttons, b, &core::StudioButtonView::button);
            EXPECT_NE(it, v.buttons.end());
            return it != v.buttons.end() ? center(it->rect) : Vec2{};
        };
        const auto variant = [&]() -> const core::MeasureOptions& {
            return tour.menu().studio().studio().scenario()->stages.front().variants.front();
        };
        // Мастер (D-101) — «Новый» в окне «Сценарии» «Конструктора» (D-113).
        const auto open_wizard = [&] {
            if (tour.menu().panel() != core::Panel::Studio) tour.click(center(core::kMenuStudio));
            const core::StudioScreen& st = tour.menu().studio();
            const core::ListView v = st.lists().scenarios_view(content(core::DockWindow::Scenarios),
                                                               st.studio(), st.measure());
            const auto it = std::ranges::find(v.buttons, core::ListButton::New,
                                              &std::pair<core::ListButton, core::Rect>::first);
            ASSERT_NE(it, v.buttons.end());
            tour.click(center(it->second));
        };
        // Каталог (D-105, D-110, D-113): «Каталог упражнений» в настройках —
        // окно «Предустановленные» «Конструктора»; запись — щелчком, с
        // описанием; Esc — к меню.
        tour.click(center(core::mini_button(core::MiniButton::Settings)));
        tour.click(center(core::settings_builtins()));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        ASSERT_EQ(tour.menu().studio().focus(), core::DockWindow::Presets);
        {
            const core::StudioScreen& st = tour.menu().studio();
            const core::ListView v = st.lists().presets_view(content(core::DockWindow::Presets),
                                                             st.studio(), st.measure());
            ASSERT_GE(v.rows.size(), 2U);
            tour.click(center(v.rows.at(1).rect));
            ASSERT_EQ(st.lists().entry(), v.rows.at(1).item);
        }
        tour.wait(core::ms(500));
        tour.shot("catalog");
        // Фильтр над списком (D-102, D-105) — щелчком: сложность.
        {
            const core::StudioScreen& st = tour.menu().studio();
            const core::ListView v = st.lists().presets_view(content(core::DockWindow::Presets),
                                                             st.studio(), st.measure());
            tour.click(center(v.filter));
            ASSERT_NE(st.lists().presets_filter(st.studio()), core::ListFilter{});
        }
        tour.shot("catalog_filter");
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);
        ASSERT_EQ(tour.profile().scenarios.size(), core::builtin_scenarios().size());
        // Мастер упражнения (D-101): «Новый» в «Сценариях» — мастер; шаги с
        // живым предпросмотром — бот играет замер шага, у каждого вида свой.
        open_wizard();
        ASSERT_EQ(tour.menu().panel(), core::Panel::Wizard);
        const auto answer = [&](int i) { tour.click(center(core::wizard_answer(i))); };
        const auto next = [&] {
            tour.click(center(core::wizard_button(core::WizardButton::Next)));
        };
        tour.wait(core::ms(1500));
        tour.shot("wizard_skill");
        next();
        answer(1);  // несколько целей сразу
        tour.shot("wizard_setting");
        next();
        answer(1);  // движутся
        tour.shot("wizard_targets");
        next();
        answer(1);  // две кнопки по цвету
        tour.wait(core::ms(1000));
        tour.shot("wizard_action");
        next();
        answer(3);  // точность и реакция
        ASSERT_TRUE(core::has_condition(tour.menu().wizard().stage()));
        tour.shot("wizard_success");
        next();
        ASSERT_TRUE(tour.menu().wizard().last());
        answer(1);  // меньше цель
        ASSERT_TRUE(tour.menu().wizard().stage().adapt.active());
        tour.click(center(core::wizard_row(2)));  // разминка
        ASSERT_TRUE(tour.menu().wizard().warmup());
        tour.wait(core::ms(1500));
        tour.shot("wizard_harder");
        // 3D: площадка, перебежка с ножом; сигнал с пустыми пробами.
        const auto tab = [&](core::WizardStep s) {
            tour.click(center(core::wizard_step_tab(static_cast<int>(s))));
        };
        tab(core::WizardStep::Skill);
        answer(static_cast<int>(core::Skill::Peek));
        tab(core::WizardStep::Setting);
        answer(1);
        tab(core::WizardStep::Targets);
        answer(3);
        ASSERT_EQ(tour.menu().wizard().options().dash, core::Dash::Knife);
        tour.wait(core::ms(2500));
        tour.shot("wizard_peek");
        tab(core::WizardStep::Skill);
        answer(static_cast<int>(core::Skill::Signal));
        tab(core::WizardStep::Targets);
        answer(1);
        ASSERT_TRUE(tour.menu().wizard().options().catch_trials);
        tour.wait(core::ms(2000));
        tour.shot("wizard_signal");
        // «Пустой сценарий» на первом шаге — новый свой сценарий вкладкой
        // «Конструктора» (D-110): правка — окнами, со сменой цвета окна и с
        // 3D (D-58), у 3D — и площадка (D-61).
        tab(core::WizardStep::Skill);
        tour.click(center(core::wizard_button(core::WizardButton::Back)));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        ASSERT_NE(tour.menu().studio().studio().scenario(), nullptr);
        const int made = tour.menu().studio().studio().scenario()->id;
        ASSERT_EQ(tour.profile().scenarios.size(), core::builtin_scenarios().size() + 1);
        tour.shot("studio_new");
        // Заготовки (D-92): список; Esc закрывает только его.
        {
            const core::StudioScreen& st = tour.menu().studio();
            tour.click(center(
                st.panes().options_view(content(core::DockWindow::Options), st.studio()).presets));
            ASSERT_TRUE(st.panes().presets_open());
            tour.shot("studio_new_presets");
            tour.key(core::Key::Escape);
            ASSERT_FALSE(st.panes().presets_open());
            ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        }
        // Пустые пробы (D-83), подсказка (D-86) и выбор кнопки (D-84) — у
        // смены цвета; «Начать» — замер вкладки: замер и итог со строками
        // пустых проб и ложных подсказок; «В меню» — снова «Конструктор».
        edit([](core::StudioState& s) {
            core::MeasureOptions& o = s.stages.front().variants.front();
            o.stimulus = core::Stimulus::Screen;
            o.catch_trials = true;
            o.cue = true;
            o.choice = core::Buttons::Two;
            o = core::normalized(o);
        });
        ASSERT_TRUE(variant().catch_trials && variant().cue);
        ASSERT_EQ(variant().choice, core::Buttons::Two);
        tour.shot("studio_screen_catch");
        tour.click(studio_button(core::StudioButton::Start));
        tour.wait(core::kCountdown);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Game);
        // Рамка подсказки — снимок, как только загорелась.
        for (int i = 0; i < 600 && !tour.flow().game()->cue_lit(tour.now()); ++i)
            tour.frame();
        ASSERT_TRUE(tour.flow().game()->cue_lit(tour.now()));
        tour.shot("custom_cue_game");
        // Сигнал выбора — цветом кнопки и с её меткой.
        for (int i = 0; i < 600 && !tour.flow().game()->signal_lit(tour.now()); ++i)
            tour.frame();
        ASSERT_TRUE(tour.flow().game()->signal_lit(tour.now()));
        tour.shot("custom_choice_game");
        tour.play(core::ms(8'000));
        tour.key(core::Key::Escape);
        tour.wait(core::kResultButtonsDelay);
        tour.shot("custom_catch_over");
        tour.wait(core::kResultButtonsDelay);
        tour.click(
            center(core::result_button(core::ResultButton::Menu, tour.flow().replay_offered())));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        edit([](core::StudioState& s) {
            core::MeasureOptions o;
            o.stimulus = core::Stimulus::Peek;
            o.arena = core::Arena::Yard;
            s.stages.front().variants.front() = core::normalized(o);
        });
        ASSERT_EQ(variant().arena, core::Arena::Yard);
        tour.wait(core::ms(1000));
        tour.shot("studio_yard");
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);
        // «✎» у «Классики» — её вкладка (D-110). Этапы (D-97): «+» — второй
        // этап, «Переход» — медиана ≤ 300 мс, «Усложнять» (D-100); «О
        // сценарии» (D-102) — описание в три строки, метки, автор и
        // сложность. «Начать» — оба этапа: отсчёт с этапом, итог этапа,
        // повтор, итог сценария; после — снова «Конструктор»; Ctrl+Z — всё
        // назад; новый сценарий мастера — удалить.
        tour.wait(kMenuSettled);  // после замера меню въезжает заново
        tour.click(center(core::menu_row_edit(shown_at(1), core::ms(10'000))));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        ASSERT_EQ(tour.menu().studio().studio().scenario()->id, tour.profile().scenarios[1].id);
        {
            const core::StudioScreen& st = tour.menu().studio();
            tour.click(center(
                st.panes()
                    .stages_view(content(core::DockWindow::Stages), st.studio(), st.measure())
                    .stage_tabs.back()));
            ASSERT_EQ(st.studio().scenario()->stages.size(), 2U);
            tour.shot("studio_classic_stages");
            edit([](core::StudioState& s) {
                core::step_stage(s.stages[1], core::StageRow::Reaction, 1);
                core::step_stage(s.stages[1], core::StageRow::Attempts, -1);
            });
            ASSERT_EQ(st.studio().scenario()->stages[1].attempts, 2);
            tour.shot("studio_classic_transition");
            edit([](core::StudioState& s) {
                core::cycle_adaptation(s.stages[1], s.stages[1].variants.front());
            });
            ASSERT_TRUE(st.studio().scenario()->stages[1].adapt.active());
            tour.shot("studio_classic_adapt");
            edit([](core::StudioState& s) {
                core::set_adaptation(s.stages[1], std::nullopt, s.stages[1].variants.front());
            });
            edit([&](core::StudioState& s) {
                s.about.description =
                    en ? "Classic targets at the center of the field, then a color stage: "
                         "aim first, then pure reaction. Two stages, the second one "
                         "only after a median under 300 ms. Warm-up before ranked games."
                       : "Классические цели в центре поля, затем этап на цвет: сперва "
                         "точность, потом чистая реакция. Два этапа, второй — после "
                         "медианы до 300 мс. Разминка перед рейтинговыми играми.";
                s.about.tags = en ? std::vector<std::string>{"aim", "warm-up", "color"}
                                  : std::vector<std::string>{"точность", "разминка", "цвет"};
                s.about.author = "DP";
                s.about.difficulty = core::Difficulty::Expert;
            });
            tour.shot("studio_classic_about");
        }
        tour.click(studio_button(core::StudioButton::Start));
        tour.wait(core::ms(500));
        ASSERT_NE(tour.flow().scenario(), nullptr);
        tour.shot("stage_1_countdown");
        tour.wait(core::kCountdown);
        tour.key(core::Key::Escape);
        tour.wait(core::kResultButtonsDelay);
        tour.shot("stage_1_over");
        tour.key(core::Key::Space);
        tour.wait(core::kCountdown);
        tour.key(core::Key::Escape);  // реакций нет — условие не выполнено
        tour.wait(core::kResultButtonsDelay);
        tour.shot("stage_2_over_retry");
        tour.key(core::Key::Enter);
        tour.wait(core::ms(500));
        tour.shot("stage_2_retry_countdown");
        tour.wait(core::kCountdown);
        tour.key(core::Key::Escape);
        tour.wait(core::kResultButtonsDelay);
        tour.key(core::Key::Space);
        ASSERT_EQ(tour.flow().screen(), core::Screen::ScenarioOver);
        tour.wait(core::kResultButtonsDelay);
        tour.shot("scenario_over");
        tour.key(core::Key::M);
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        for (int i = 0; i < 20 && tour.menu().studio().studio().can_undo(); ++i)
            tour.ctrl_key(core::Key::Shortcut, 'z');
        ASSERT_FALSE(tour.menu().studio().studio().can_undo());
        ASSERT_EQ(tour.profile().scenarios[1].stages.size(), 1U);
        tour.menu().studio().studio().remove(made);
        tour.frame();
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);
        ASSERT_EQ(tour.profile().scenarios.size(), core::builtin_scenarios().size());

        // «Конструктор» (D-110): «✎» — сценарий вкладкой; свёрнутое окно —
        // ярлыком внизу; Esc — к меню.
        tour.wait(kMenuSettled);
        tour.click(center(core::menu_row_edit(shown_at(1), core::ms(10'000))));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        tour.shot("studio");
        {
            // Окно «Код» (D-111): щелчок — фокус и курсор; ошибка — внизу;
            // подсказки; контекстное меню; Ctrl+Z окна — назад.
            const std::optional<core::Rect> code = tour.menu().studio().code_content();
            ASSERT_TRUE(code.has_value());
            tour.click({.x = code->x1 + 60.0, .y = code->y1 + 40.0});
            ASSERT_TRUE(tour.menu().studio().wants_text());
            tour.shot("studio_code");
            tour.type("x");
            ASSERT_TRUE(tour.menu().studio().studio().code_error().has_value());
            tour.shot("studio_code_error");
            tour.ctrl_key(core::Key::Shortcut, 'z');
            ASSERT_FALSE(tour.menu().studio().studio().code_error().has_value());
            tour.ctrl_key(core::Key::Space);
            ASSERT_TRUE(tour.menu().studio().code().hints_open());
            tour.shot("studio_code_hints");
            tour.key(core::Key::Escape);
            tour.click({.x = code->x1 + 60.0, .y = code->y1 + 40.0}, core::MouseButton::Right);
            ASSERT_TRUE(tour.menu().studio().code().menu().is_open());
            tour.shot("studio_code_menu");
            // «Копировать синтаксис для ИИ» (D-111) — в буфер, уведомление.
            const auto& items = tour.menu().studio().code().menu().rows();
            const auto syntax =
                std::ranges::find(items, core::EditCommand::Syntax, &core::EditMenuRow::command);
            ASSERT_NE(syntax, items.end());
            tour.click(center(syntax->rect));
            ASSERT_FALSE(tour.menu().studio().code().menu().is_open());
            tour.frame();
            tour.shot("studio_syntax_copied");
            ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        }
        {
            // «Этапы», «Опции», «О сценарии» (D-110): «+» этапа, список
            // заготовок, набор имени; Ctrl+Z вкладки — всё назад.
            const core::StudioScreen& st = tour.menu().studio();
            const std::optional<core::Rect> stages = st.content_of(core::DockWindow::Stages);
            const std::optional<core::Rect> options = st.content_of(core::DockWindow::Options);
            const std::optional<core::Rect> about = st.content_of(core::DockWindow::About);
            ASSERT_TRUE(stages && options && about);
            const std::string name = st.studio().scenario()->name;
            tour.click(center(
                st.panes().stages_view(*stages, st.studio(), st.measure()).stage_tabs.back()));
            ASSERT_EQ(st.studio().scenario()->stages.size(), 2U);
            tour.shot("studio_stages");
            const core::Rect presets = st.panes().options_view(*options, st.studio()).presets;
            tour.click(center(presets));
            ASSERT_TRUE(st.panes().presets_open());
            tour.shot("studio_presets");
            tour.click(center(presets));
            ASSERT_FALSE(st.panes().presets_open());
            tour.click(center(st.panes().about_view(*about).lines.front().second));
            ASSERT_TRUE(st.wants_text());
            tour.type("!");
            tour.shot("studio_about");
            tour.key(core::Key::Escape);
            tour.ctrl_key(core::Key::Shortcut, 'z');
            tour.ctrl_key(core::Key::Shortcut, 'z');
            ASSERT_EQ(st.studio().scenario()->stages.size(), 1U);
            ASSERT_EQ(st.studio().scenario()->name, name);
        }
        {
            // «Сценарии» и «Предустановленные» (D-110): «Удалить» ждёт
            // второго щелчка; запись каталога с описанием; «Новый» —
            // мастер, Esc — снова «Конструктор».
            const core::StudioScreen& st = tour.menu().studio();
            const std::optional<core::Rect> own = st.content_of(core::DockWindow::Scenarios);
            const std::optional<core::Rect> presets = st.content_of(core::DockWindow::Presets);
            ASSERT_TRUE(own && presets);
            const auto button = [&](core::ListButton b) {
                const core::ListView v = st.lists().scenarios_view(*own, st.studio(), st.measure());
                const auto it = std::ranges::find(v.buttons, b,
                                                  &std::pair<core::ListButton, core::Rect>::first);
                return center(it->second);
            };
            tour.click(button(core::ListButton::Delete));
            ASSERT_TRUE(st.lists().delete_armed());
            const core::ListView pv = st.lists().presets_view(*presets, st.studio(), st.measure());
            tour.click(center(pv.rows.at(1).rect));
            ASSERT_FALSE(st.lists().delete_armed());
            tour.click(button(core::ListButton::Delete));
            tour.shot("studio_lists");
            tour.click(button(core::ListButton::New));
            ASSERT_EQ(tour.menu().panel(), core::Panel::Wizard);
            tour.key(core::Key::Escape);
            ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
            ASSERT_EQ(tour.profile().scenarios.size(), core::builtin_scenarios().size());
        }
        {
            // «Предпросмотр» — показ правимого варианта; «Нейросеть» (D-98,
            // D-110) — во всё окно, когда прочие свёрнуты: без ключа —
            // подсказка; запрос и ответ модели — ответами по образцу
            // Anthropic вместо сети: план, «Применить», «Вернуть прежний»,
            // настройки; запись игры (D-99).
            const core::StudioScreen& st = tour.menu().studio();
            tour.wait(core::ms(500));
            tour.shot("studio_preview");
            for (int i = 0; i < core::kDockWindows; ++i) {
                const auto w = static_cast<core::DockWindow>(i);
                if (w == core::DockWindow::Ai) continue;
                const core::StudioView v = st.view();
                const auto pane = std::ranges::find(v.dock.panes, w, &core::DockPane::window);
                ASSERT_NE(pane, v.dock.panes.end());
                tour.click(center(pane->collapse));
            }
            ASSERT_TRUE(st.ai_area().has_value());
            const core::Rect area = *st.ai_area();
            tour.shot("studio_ai");
            tour.click(center(core::ai_request_box(area)));
            tour.type(en ? "Add a color stage and make the condition stricter"
                         : "Добавь этап на цвет и сделай условие строже");
            tour.menu().ai().set_key_state({});
            tour.key(core::Key::Enter);
            ASSERT_EQ(tour.menu().ai().state(), core::AiState::Idle);
            tour.shot("studio_ai_no_key");
            tour.menu().ai().set_key_state(
                {.has_key = true, .tail = "abcd", .persistent = true, .why = {}});
            int calls = 0;
            tour.screens().ai_session().set_fake([&](const core::HttpRequest&) {
                ++calls;
                if (calls == 1)
                    return platform::HttpResponse{
                        .status = 200,
                        .body =
                            R"({"content":[{"type":"tool_use","id":"t1","name":"add_stage",)"
                            R"("input":{"options":{"stimulus":"screen"}}},{"type":"tool_use",)"
                            R"("id":"t2","name":"set_condition","input":{"stage":2,"accuracy":80}}],)"
                            R"("stop_reason":"tool_use","usage":{"input_tokens":1500,"output_tokens":90}})",
                        .error = {}};
                return platform::HttpResponse{
                    .status = 200,
                    .body =
                        std::string(R"({"content":[{"type":"text","text":")") +
                        (en ? "Added a color stage and an accuracy condition."
                            : "Добавил этап на цвет и условие точности.") +
                        R"("}],"stop_reason":"end_turn","usage":{"input_tokens":1800,"output_tokens":20}})",
                    .error = {}};
            });
            const auto stages = [&] { return st.studio().scenario()->stages.size(); };
            const std::size_t stages_before = stages();
            tour.key(core::Key::Enter);
            ASSERT_EQ(tour.menu().ai().state(), core::AiState::Done);
            ASSERT_TRUE(tour.menu().ai().can_apply());
            EXPECT_EQ(calls, 2);
            tour.shot("studio_ai_plan");
            tour.click(center(core::ai_apply(area)));
            ASSERT_EQ(stages(), stages_before + 1);
            tour.shot("studio_ai_applied");
            tour.click(center(core::ai_revert(area)));
            ASSERT_EQ(stages(), stages_before);
            tour.click(center(core::ai_settings_open(area)));
            ASSERT_TRUE(tour.menu().ai().settings_open());
            tour.shot("studio_ai_settings");
            tour.menu().ai().set_key_state(
                {.has_key = false, .tail = {}, .persistent = false, .why = std::string(200, 'x')});
            tour.frame();
            tour.shot("studio_ai_storage_unavailable");
            for (int i = 0; i < 3; ++i)
                tour.click(center(core::ai_setting_row(core::AiSettingRow::Provider, area)));
            ASSERT_EQ(tour.menu().ai().settings().provider, core::Provider::Custom);
            tour.shot("studio_ai_settings_custom");
            tour.click(center(core::ai_setting_row(core::AiSettingRow::Provider, area)));
            tour.click(center(core::ai_settings_close(area)));
            // «По видео…» (D-99): ffmpeg подменён — проверка, длительность,
            // кадр шкалы и кадры отрезка сразу; ответ диалога файла —
            // панели.
            tour.screens().video_session().set_fake([](platform::VideoTask::Kind kind) {
                platform::VideoResult r;
                r.ok = true;
                switch (kind) {
                    case platform::VideoTask::Kind::Check: r.version = "7.1"; break;
                    case platform::VideoTask::Kind::Probe: r.duration_s = 83.4; break;
                    case platform::VideoTask::Kind::Thumb: r.thumb_bmp = scene_bmp(); break;
                    case platform::VideoTask::Kind::Frames:
                        r.frames = {"JPG1", "JPG2", "JPG3"};
                        break;
                }
                return r;
            });
            tour.click(center(core::ai_video_open(area)));
            ASSERT_TRUE(tour.menu().ai().video_open());
            tour.frame();
            EXPECT_TRUE(tour.menu().ai().ffmpeg_ok());
            tour.shot("studio_ai_video_empty");
            tour.menu().ai().video_chosen(en ? "/home/player/Videos/peek.mkv"
                                             : "/home/player/Видео/выглядывание.mkv");
            tour.frame();
            tour.frame();
            ASSERT_EQ(tour.menu().ai().video().duration_s, 83.4);
            ASSERT_FALSE(tour.menu().ai().video().thumb.empty());
            tour.click(center(core::ai_video_game(area)));
            tour.type("CS2");
            for (int i = 0; i < 4; ++i)
                tour.click(center(core::ai_video_start_plus(area)));
            tour.frame();
            tour.shot("studio_ai_video");
            tour.click(center(core::ai_apply(area)));
            ASSERT_TRUE(tour.menu().ai().video().attached);
            tour.shot("studio_ai_video_attached");
            // Разговор с кадрами: в первом сообщении — три изображения;
            // модель ставит этап выглядывания и пометки уверенности.
            const int stage = static_cast<int>(stages()) + 1;
            int video_calls = 0;
            std::size_t images = 0;
            tour.screens().ai_session().set_fake([&](const core::HttpRequest& r) {
                ++video_calls;
                for (std::size_t at = r.body.find(R"("type":"image")"); at != std::string::npos;
                     at = r.body.find(R"("type":"image")", at + 1))
                    ++images;
                if (video_calls == 1)
                    return platform::HttpResponse{
                        .status = 200,
                        .body = std::format(
                            R"({{"content":[{{"type":"tool_use","id":"v1","name":"add_stage",)"
                            R"("input":{{"options":{{"stimulus":"peek","arena":"doorway",)"
                            R"("lifetime_ms":400}}}}}},{{"type":"tool_use","id":"v2",)"
                            R"("name":"mark_confidence","input":{{"stage":{},"option":"arena",)"
                            R"("confidence":"confirmed"}}}},{{"type":"tool_use","id":"v3",)"
                            R"("name":"mark_confidence","input":{{"stage":{},)"
                            R"("option":"lifetime_ms","confidence":"estimated","note":"{}"}}}}],)"
                            R"("stop_reason":"tool_use","usage":{{"input_tokens":5000,)"
                            R"("output_tokens":120}}}})",
                            stage, stage, en ? "visible in 4 frames" : "виден 4 кадра"),
                        .error = {}};
                return platform::HttpResponse{
                    .status = 200,
                    .body =
                        std::string(R"({"content":[{"type":"text","text":")") +
                        (en ? "Added a doorway peek. Missing: the frame where the enemy appears."
                            : "Добавил выглядывание из проёма. Не хватает кадра, где враг "
                              "появляется.") +
                        R"("}],"stop_reason":"end_turn","usage":{"input_tokens":300,)"
                        R"("output_tokens":40,"cache_read_input_tokens":5000}})",
                    .error = {}};
            });
            // Ключ — снова «задан»: смена поставщика спросила настоящее
            // хранилище.
            tour.menu().ai().set_key_state(
                {.has_key = true, .tail = "abcd", .persistent = true, .why = {}});
            tour.key(core::Key::Enter);
            tour.frame();
            ASSERT_EQ(tour.menu().ai().state(), core::AiState::Done)
                << tour.menu().ai().notice() << tour.menu().ai().outcome().error;
            EXPECT_EQ(video_calls, 2);
            EXPECT_EQ(images, 6U) << "три кадра — в каждом из двух обращений";
            tour.shot("studio_ai_video_plan");
            tour.click(center(core::ai_discard(area)));
            tour.screens().video_session().set_fake({});
            tour.screens().ai_session().set_fake({});
            // Расход — по ответам: четыре обращения и их токены.
            EXPECT_EQ(tour.files().ai().usage.requests, 4);
            EXPECT_EQ(tour.files().ai().usage.tokens_total,
                      1500 + 90 + 1800 + 20 + 5000 + 120 + 300 + 40 + 5000);
            ASSERT_EQ(stages(), stages_before);
        }
        {
            const core::StudioView sv = tour.menu().studio().view();
            tour.click(center(sv.dock.panes.front().collapse));
            ASSERT_FALSE(tour.menu().studio().view().dock.labels.empty());
            tour.shot("studio_collapsed");
            tour.click(center(sv.buttons.at(1).rect));  // «Раскладка по умолчанию»
            ASSERT_EQ(tour.menu().studio().dock().layout(), core::default_dock_layout());
        }
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);

        // Наборы: отсчёт, замер ботом, итог; у «Классики» — реплей с итога.
        for (int i = 0; i < core::kPresetCount; ++i) {
            // Кнопки наборов появляются заново после входа в меню.
            tour.wait(kMenuSettled);
            start_row(i);
            tour.wait(core::ms(500));
            tour.shot(std::format("preset_{}_countdown", i));
            tour.wait(core::kCountdown);
            ASSERT_EQ(tour.flow().screen(), core::Screen::Game) << i;
            tour.play(core::ms(3'000));
            tour.shot(std::format("preset_{}_game", i));
            tour.key(core::Key::Escape);
            ASSERT_EQ(tour.flow().screen(), core::Screen::GameOver) << i;
            tour.shot(std::format("preset_{}_over_early", i));
            tour.wait(core::kResultButtonsDelay);
            tour.shot(std::format("preset_{}_over", i));
            if (i == 1) {
                ASSERT_TRUE(tour.flow().replay_offered());
                tour.click(center(core::result_button(core::ResultButton::Replay, true)));
                tour.wait(core::ms(1'500));
                tour.shot("preset_1_replay");
                tour.key(core::Key::Escape);
                tour.shot("preset_1_over_back");
            }
            tour.click(center(
                core::result_button(core::ResultButton::Menu, tour.flow().replay_offered())));
            ASSERT_EQ(tour.flow().screen(), core::Screen::Menu) << i;
        }
        // Узоры 3D (D-104): каждый набор в каждой сцене — проход, площадка,
        // два прохода, круг, здание; «Полигон» — в наборах выше. Сцены от
        // шрифта и языка не зависят — один прогон обхода.
        if (font == 0 && width == core::kWindowWidth && language == core::Lang::Ru) {
            for (const core::TextureSet set :
                 {core::TextureSet::Neon, core::TextureSet::Minimal, core::TextureSet::None}) {
                tour.profile().settings.textures = set;
                for (const int preset : {5, 6, 8, 12, 14}) {
                    tour.wait(kMenuSettled);
                    start_row(preset);
                    tour.wait(core::kCountdown + core::ms(500));
                    ASSERT_EQ(tour.flow().screen(), core::Screen::Game) << preset;
                    tour.play(core::ms(1'500));
                    tour.shot(std::format("textures_{}_{}", core::texture_set_word(set), preset));
                    tour.key(core::Key::Escape);
                    tour.wait(core::kResultButtonsDelay);
                    tour.click(center(core::result_button(core::ResultButton::Menu,
                                                          tour.flow().replay_offered())));
                    ASSERT_EQ(tour.flow().screen(), core::Screen::Menu) << preset;
                }
            }
            tour.profile().settings.textures = core::TextureSet::Polygon;
        }
        // Страница «Классики» после замеров (D-90): «★» в её строке, реплей
        // рекорда с неё; рекорд на плашке — та же страница; «История» — «Все
        // наборы».
        tour.wait(kMenuSettled);  // кнопки меню на месте
        tour.click(center(core::menu_row_page(shown_at(1), core::ms(10'000))));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Scenario);
        tour.shot("page_after");
        // Реплеи сценария (D-95): «☆» у свежего замера — «Избранные» с ним;
        // снова «★» — избранных нет; «Все» — назад. Часы обхода стоят
        // (kWhen): дата избранного — у всех замеров, они все в списке.
        tour.click(center(core::page_run_star(0)));
        tour.click(center(core::page_filter(1)));
        ASSERT_TRUE(tour.menu().page_favorites());
        ASSERT_FALSE(tour.menu().page_runs().empty());
        tour.shot("page_favorites");
        tour.click(center(core::page_run_star(0)));
        ASSERT_TRUE(tour.menu().page_runs().empty());
        tour.shot("page_favorites_empty");
        tour.click(center(core::page_filter(0)));
        ASSERT_FALSE(tour.menu().page_favorites());
        // «Усложнять» (D-100): вместо рекорда сценария — ступень и лучшая;
        // набор страницы — на ступени игрока. Правило и ступень — прямо в
        // профиль, страница — заново.
        {
            core::Scenario& classic =
                *core::find_scenario(tour.profile(), tour.menu().page_scenario());
            const std::vector<core::Stage> stages = classic.stages;
            classic.stages.front().adapt =
                core::default_adaptation(core::AdaptOption::Lifetime, core::main_options(classic));
            classic.stages.front().pass_accuracy = core::kAdaptAccuracy;
            core::set_adapt_state(classic, 0,
                                  {.step = 3,
                                   .streak = 1,
                                   .best = 3,
                                   .rule = core::adapt_rule_key(classic.stages.front().adapt)});
            tour.key(core::Key::Escape);
            tour.click(center(core::menu_row_page(shown_at(1), core::ms(10'000))));
            ASSERT_EQ(tour.menu().panel(), core::Panel::Scenario);
            tour.shot("page_adaptive");
            classic.stages = stages;
            classic.adapt.clear();
            tour.key(core::Key::Escape);
            tour.click(center(core::menu_row_page(shown_at(1), core::ms(10'000))));
        }
        tour.click(center(core::page_replay()));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Replay);
        tour.wait(core::ms(1'500));
        tour.shot("replay");
        tour.key(core::Key::Escape);
        if (tour.menu().panel() != core::Panel::None) tour.key(core::Key::Escape);
        tour.click(center(core::plate_record()));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Scenario);
        tour.key(core::Key::Escape);
        tour.shot("menu_plate_record");
        tour.click(center(core::mini_button(core::MiniButton::History)));
        tour.click(center(core::history_tab(1)));
        ASSERT_TRUE(tour.menu().history_sets());
        tour.shot("history_sets");
        tour.key(core::Key::Escape);
        // Esc в меню — плашка «Выйти из программы?», Esc — обратно (D-62).
        tour.key(core::Key::Escape);
        ASSERT_TRUE(tour.menu().quit_asked());
        tour.shot("quit");
        tour.key(core::Key::Escape);
        ASSERT_FALSE(tour.menu().quit_asked());
        // История с замерами и уведомление поверх панели.
        tour.click(center(core::mini_button(core::MiniButton::History)));
        tour.shot("history");
        tour.screens().message(
            language == core::Lang::En
                ? "Notification check: a long text wraps and stays inside the window — "
                  "D:\\Very\\long\\saves\\folder\\path\\AimTrainer\\"
                : "Проверка уведомления: длинный текст переносится и не выходит за окно — "
                  "D:\\Очень\\длинная\\папка\\сохранений\\AimTrainer\\");
        tour.frame();  // уведомление появляется с первого кадра, где нарисовано
        tour.wait(core::ms(400));
        tour.shot("history_toast");
        tour.key(core::Key::Escape);
        // «Здоровье» (D-88, D-96): пусто, опрос, плашка новой серии; замер —
        // отсчёт, сигнал своего цвета, реакция числом, Esc — прерванная
        // сессия; затем — с нормой, ухудшением и советом врачу.
        tour.click(center(core::mini_button(core::MiniButton::Health)));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Health);
        tour.shot("health_empty");
        tour.click(center(core::health_birth(2)));
        tour.click(center(core::health_start()));
        ASSERT_EQ(tour.menu().panel(), core::Panel::HealthSurvey);
        tour.click(center(core::survey_plus(0)));
        tour.click(center(core::survey_plus(1)));
        tour.click(center(core::survey_row(2)));
        tour.shot("health_survey");
        tour.click(center(core::survey_button(0)));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Countdown);
        ASSERT_TRUE(tour.flow().health_running());
        tour.shot("health_countdown");
        tour.wait(core::kCountdown + core::ms(4'100));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Game);
        // Горящий сигнал — кадр одного цвета, как и задумано (D-96).
        tour.click({400, 300});
        tour.shot("health_feedback");
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Menu);
        tour.wait(kMenuSettled);
        ASSERT_EQ(tour.menu().panel(), core::Panel::Health) << "после замера — его оценка";
        ASSERT_EQ(tour.profile().health.size(), 1U);
        tour.shot("health_interrupted");
        tour.click(center(core::health_new_series()));
        ASSERT_TRUE(tour.menu().series_asked());
        tour.shot("health_series_plate");
        tour.key(core::Key::Escape);
        tour.profile().health = health_history();
        tour.frame();
        tour.shot("health_report");
        tour.key(core::Key::Escape);
        // Эффекты меню выключены (D-47).
        tour.click(center(core::mini_button(core::MiniButton::Settings)));
        tour.click(center(core::settings_toggle(core::kSettingsMenuEffectsRow)));
        tour.shot("settings_effects_off");
        tour.key(core::Key::Escape);
        tour.shot("menu_effects_off");
        // Редактор темы (D-51): встроенная «Тёмная» запишется темой «Своя 1».
        tour.click(center(core::mini_button(core::MiniButton::Settings)));
        tour.click(center(core::settings_theme_edit()));
        ASSERT_EQ(tour.menu().panel(), core::Panel::ThemeEditor);
        tour.shot("theme_editor");
        tour.click(center(core::theme_editor_row(1)));
        tour.click(center(core::theme_editor_slider(0)));
        tour.key(core::Key::PageDown);
        tour.key(core::Key::PageDown);
        tour.shot("theme_editor_end");
        tour.click(center(core::theme_editor_save()));
        tour.frame();  // уведомление «Тема … записана»
        tour.wait(core::ms(400));
        tour.shot("theme_saved");
        const std::string custom = core::trf("Своя {}", 1);
        EXPECT_EQ(tour.profile().settings.theme, custom);
        EXPECT_TRUE(platform::Storage(dir + "themes/").exists(custom + ".ini"));
        tour.key(core::Key::Escape);
        // Калибровка (D-89): ввод чисел — новый набор, он выбран; дальше
        // замеры — с поправкой.
        for (int i = 0; i < 3 && tour.menu().panel() != core::Panel::None; ++i)
            tour.key(core::Key::Escape);
        tour.click(center(core::mini_button(core::MiniButton::Settings)));
        tour.click(center(core::settings_hardware_calibrate()));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Calibration);
        tour.shot("calibration_empty");
        tour.type("LG 27GN800 + G Pro");
        for (int i = 0; i < 13; ++i)
            tour.click(center(core::calibration_plus(core::kCalibrationMonitor)));
        for (int i = 0; i < 3; ++i)
            tour.click(center(core::calibration_plus(core::kCalibrationMouse)));
        tour.shot("calibration");
        tour.click(center(core::calibration_button(core::CalibrationButton::Save)));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Settings);
        tour.frame();  // уведомление «Набор … записан и выбран»
        tour.wait(core::ms(400));
        tour.shot("settings_hardware");
        tour.key(core::Key::Escape);
        // Съёмка телефоном (D-89, способ 2): три вспышки, кадры от щелчка до
        // вспышки — общая поправка, новый набор выбран.
        for (int i = 0; i < 3 && tour.menu().panel() != core::Panel::None; ++i)
            tour.key(core::Key::Escape);
        tour.click(center(core::mini_button(core::MiniButton::Settings)));
        tour.click(center(core::settings_hardware_calibrate()));
        tour.click(center(core::calibration_tab(1)));
        ASSERT_EQ(tour.menu().calibration().method, core::HardwareMethod::Camera);
        tour.type("Phone 240 fps");
        tour.shot("calibration_camera");
        tour.click(center(core::calibration_shoot_button()));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Shoot);
        tour.shot("shoot");
        for (int i = 0; i < 3; ++i) {
            tour.click(center(core::calibration_shoot_button()));
            if (i == 0) tour.shot("shoot_flash");
            tour.wait(core::kFlashTime);
        }
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Menu);
        ASSERT_EQ(tour.menu().panel(), core::Panel::Calibration);
        ASSERT_EQ(tour.menu().shot_visible().size(), 3U);
        for (int i = 0; i < 3; ++i)
            for (int k = 0; k < 8; ++k)
                tour.click(center(core::calibration_shot_plus(i)));
        ASSERT_TRUE(tour.menu().shot_correction().has_value());
        tour.shot("calibration_camera_shots");
        tour.click(center(core::calibration_button(core::CalibrationButton::Save)));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Settings);
        tour.frame();  // уведомление «Набор … записан и выбран»
        tour.wait(core::ms(400));
        tour.shot("settings_hardware_camera");
        tour.key(core::Key::Escape);
        // Вторая мышь (D-89, способ 3): без своего сырого ввода — кнопка
        // бледная; с ним — экран замера: датчик — нажатием его кнопки,
        // опрос, смены полос с отчётами датчика через 20 мс после показа,
        // итог — в калибровке, набор записан.
        for (int i = 0; i < 3 && tour.menu().panel() != core::Panel::None; ++i)
            tour.key(core::Key::Escape);
        tour.click(center(core::mini_button(core::MiniButton::Settings)));
        tour.click(center(core::settings_hardware_calibrate()));
        tour.click(center(core::calibration_tab(2)));
        ASSERT_EQ(tour.menu().calibration().method, core::HardwareMethod::Sensor);
        tour.type("Sensor mouse");
        tour.shot("calibration_sensor_off");
        tour.click(center(core::calibration_shoot_button()));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Menu) << "без сырого ввода — нет замера";
        tour.menu().set_sensor_available(true);
        tour.click(center(core::calibration_shoot_button()));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Sensor);
        tour.shot("sensor_choose");
        constexpr std::uint64_t kSensorDevice = 7;
        const Nanoseconds pressed = tour.now();
        const core::RawReport press{
            .time = pressed, .device = kSensorDevice, .dx = 0, .dy = 0, .pressed = true};
        tour.flow().sensor_reports(std::span(&press, 1));
        tour.frame();
        tour.shot("sensor_poll");
        std::vector<core::RawReport> moves;
        for (int i = 1; i <= 250; ++i)
            moves.push_back({.time = pressed + core::ms(static_cast<std::uint64_t>(i)),
                             .device = kSensorDevice,
                             .dx = 1,
                             .dy = 0,
                             .pressed = false});
        tour.flow().sensor_reports(moves);
        tour.frame();
        tour.shot("sensor_place");
        tour.key(core::Key::Space);
        std::size_t reported = 0;
        for (int i = 0; i < 3'000 && tour.flow().sensor() != nullptr &&
                        tour.flow().sensor()->step() != core::SensorStep::Done;
             ++i) {
            tour.frame(kFrame, false);
            const core::Sensor& sensor = *tour.flow().sensor();
            std::vector<core::RawReport> seen;
            for (; reported < sensor.flips().size() && sensor.flips()[reported].presented;
                 ++reported)
                seen.push_back(
                    {.time = sensor.flips()[reported].presented.value_or(0) + core::ms(20),
                     .device = kSensorDevice,
                     .dx = 1,
                     .dy = 0,
                     .pressed = false});
            tour.flow().sensor_reports(seen);
            if (reported == 30 && seen.size() == 1) {
                tour.frame();
                tour.shot("sensor_flips");
            }
        }
        ASSERT_EQ(tour.flow().sensor()->step(), core::SensorStep::Done);
        tour.frame();
        tour.shot("sensor_done");
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Menu);
        ASSERT_TRUE(tour.menu().sensor_correction().has_value());
        for (int i = 0; i < 3; ++i)
            tour.click(center(core::sensor_mouse_plus()));
        tour.shot("calibration_sensor");
        tour.click(center(core::calibration_button(core::CalibrationButton::Save)));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Settings);
        tour.key(core::Key::Escape);

        // Свой сценарий с четырьмя кнопками (D-55): подсказка — четыре
        // кружка; имя — длинное. Мастер — «Пустой сценарий»: новый свой
        // сценарий вкладкой «Конструктора» (D-110, D-113).
        for (int i = 0; i < 3 && tour.menu().panel() != core::Panel::None; ++i)
            tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);
        tour.wait(kMenuSettled);  // кнопки меню на месте
        open_wizard();
        ASSERT_EQ(tour.menu().panel(), core::Panel::Wizard);
        tour.click(center(core::wizard_button(core::WizardButton::Back)));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        edit([&](core::StudioState& s) {
            s.name =
                en ? "Four buttons, three targets, speed-up" : "Четыре кнопки, три цели, ускорение";
            core::MeasureOptions& o = s.stages.front().variants.front();
            o.buttons = core::Buttons::Four;
            o = core::normalized(o);
        });
        ASSERT_EQ(variant().buttons, core::Buttons::Four);
        tour.shot("studio_four_buttons");
        // «Начать» — замер вкладки; после замера — снова «Конструктор».
        tour.click(studio_button(core::StudioButton::Start));
        tour.wait(core::kCountdown);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Game);
        tour.play(core::ms(3'000));
        tour.shot("custom_four_buttons_game");
        tour.key(core::Key::Escape);
        tour.wait(core::kResultButtonsDelay);
        tour.shot("custom_four_buttons_over");
        tour.wait(core::kResultButtonsDelay);
        tour.click(
            center(core::result_button(core::ResultButton::Menu, tour.flow().replay_offered())));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Menu);

        // Три цели сразу с ускорением (D-56, D-57): ступень — в панели замера.
        // С движением — самая длинная строка опций: она помещается везде.
        tour.wait(kMenuSettled);  // кнопки меню на месте
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        edit([](core::StudioState& s) {
            core::MeasureOptions& o = s.stages.front().variants.front();
            o.targets = 3;
            o.speedup = true;
            o.moving = true;
            o = core::normalized(o);
        });
        ASSERT_EQ(variant().targets, 3);
        ASSERT_TRUE(variant().speedup);
        tour.shot("studio_targets_speedup");
        tour.click(studio_button(core::StudioButton::Start));
        tour.wait(core::kCountdown);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Game);
        tour.play(core::ms(6'000));
        EXPECT_EQ(tour.flow().game()->targets().size(), 3U);
        tour.shot("custom_targets_speedup_game");
        tour.key(core::Key::Escape);
        tour.wait(core::kResultButtonsDelay);
        tour.shot("custom_targets_speedup_over");
        tour.wait(core::kResultButtonsDelay);
        tour.click(
            center(core::result_button(core::ResultButton::Menu, tour.flow().replay_offered())));
        // Сценарий — уже свой и закреплён (автосохранение, D-110): Esc — к
        // меню, он выбран; список длиннее экрана — с полосой прокрутки.
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);
        ASSERT_EQ(tour.profile().scenarios.size(), core::builtin_scenarios().size() + 1);
        tour.wait(kMenuSettled);  // кнопки меню на месте
        tour.shot("menu_custom_long");
        // Страница длинного сценария и «Все наборы» с его замерами (D-90).
        tour.click(center(core::plate_record()));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Scenario);
        tour.shot("page_custom_long");
        tour.key(core::Key::Escape);
        tour.click(center(core::mini_button(core::MiniButton::History)));
        tour.click(center(core::history_tab(1)));
        tour.shot("history_sets_custom_long");
        tour.key(core::Key::Escape);

        // 3D на площадке: далеко, три противника, без ходьбы (D-61) — опций
        // 3D больше всего; бот всё равно жмёт W. Тот же длинный сценарий:
        // «✎» — его вкладка.
        tour.wait(kMenuSettled);  // кнопки меню на месте
        const int saved = tour.menu().pins() - 1;
        tour.click(
            center(core::menu_row_edit(saved - tour.menu().list_scroll(), core::ms(10'000))));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        ASSERT_EQ(tour.menu().studio().studio().scenario()->id, tour.profile().pinned.back());
        // Признаки перед выходом (D-86): тень у ящика и шаги.
        edit([](core::StudioState& s) {
            core::MeasureOptions& o = s.stages.front().variants.front();
            o.stimulus = core::Stimulus::Peek;
            o.arena = core::Arena::Yard;
            o.range = core::Range::Far;
            o.walking = false;
            o.cue = true;
            o = core::normalized(o);
        });
        ASSERT_EQ(variant().range, core::Range::Far);
        ASSERT_FALSE(variant().walking);
        ASSERT_TRUE(variant().cue);
        ASSERT_EQ(variant().targets, 3) << "три цели — три противника";
        tour.shot("studio_yard_far");
        tour.click(studio_button(core::StudioButton::Start));
        tour.wait(core::kCountdown);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Game);
        // Тень признака — снимок, как только появилась у кого-нибудь.
        const auto cue_shown = [&] {
            const core::Game& g = *tour.flow().game();
            return std::ranges::any_of(g.enemies(), [&](const core::Game::Enemy3D& e) {
                return g.cue_shown(e, tour.now());
            });
        };
        for (int i = 0; i < 600 && !cue_shown(); ++i)
            tour.frame();
        ASSERT_TRUE(cue_shown());
        // Взгляд — на угол ящика с тенью.
        for (const core::Game::Enemy3D& e : tour.flow().game()->enemies()) {
            if (!e.cue_peek || !tour.flow().game()->cue_shown(e, tour.now())) continue;
            const core::Vec3 corner = e.cue_peek->exit_corner();
            const core::View v =
                core::view_at({corner.x, 0.0, corner.z}, tour.flow().game()->spot());
            tour.move({v.yaw, v.pitch});
            break;
        }
        tour.shot("custom_yard_cue");
        tour.play(core::ms(6'000));
        EXPECT_EQ(tour.flow().game()->enemies().size(), 3U);
        EXPECT_EQ(tour.flow().game()->spot(), core::Spot{}) << "без ходьбы — на месте";
        tour.shot("custom_yard_game");
        tour.key(core::Key::Escape);
        tour.wait(core::kResultButtonsDelay);
        tour.shot("custom_yard_over");
        tour.wait(core::kResultButtonsDelay);
        tour.click(
            center(core::result_button(core::ResultButton::Menu, tour.flow().replay_offered())));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);
        tour.wait(kMenuSettled);  // кнопки меню на месте
        tour.shot("menu_custom_yard");
        // Удаление сценария с реплеями (D-87, D-110): первая видимая строка —
        // свой, сыгранный выше из списка; «Удалить» в окне «Сценарии» ждёт
        // второго щелчка, внизу окна — сколько реплеев уйдёт; щелчок мимо —
        // оставить.
        tour.click(center(core::menu_row_edit(shown_at(0), core::ms(10'000))));
        ASSERT_EQ(tour.menu().panel(), core::Panel::Studio);
        {
            const core::StudioScreen& st = tour.menu().studio();
            const int doomed = st.studio().scenario()->id;
            ASSERT_EQ(st.lists().selected(), doomed);
            const core::ListView v = st.lists().scenarios_view(content(core::DockWindow::Scenarios),
                                                               st.studio(), st.measure());
            const auto del = std::ranges::find(v.buttons, core::ListButton::Delete,
                                               &std::pair<core::ListButton, core::Rect>::first);
            ASSERT_NE(del, v.buttons.end());
            tour.click(center(del->second));
            ASSERT_TRUE(st.lists().delete_armed());
            ASSERT_GT(tour.files().replays_of(doomed).total(), 0);
            tour.shot("studio_delete_replays");
            tour.click(center(content(core::DockWindow::Presets)));
            ASSERT_FALSE(st.lists().delete_armed());
            ASSERT_NE(core::find_scenario(tour.profile(), doomed), nullptr);
        }
        tour.key(core::Key::Escape);
        ASSERT_EQ(tour.menu().panel(), core::Panel::None);
        tour.wait(kMenuSettled);
        // Список листается колёсиком (D-65).
        tour.wheel(-3.0F);
        ASSERT_GT(tour.menu().list_scroll(), 0);
        tour.shot("menu_list_scrolled");
        tour.wheel(3.0F);

        // Второй замер «Классики»: на графике меню — кривая, а не точка.
        start_row(1);
        tour.wait(core::kCountdown);
        ASSERT_EQ(tour.flow().screen(), core::Screen::Game);
        tour.play(core::ms(3'000));
        tour.key(core::Key::Escape);
        tour.wait(core::kResultButtonsDelay);
        tour.click(
            center(core::result_button(core::ResultButton::Menu, tour.flow().replay_offered())));
        ASSERT_EQ(tour.flow().screen(), core::Screen::Menu);
        tour.wait(kMenuSettled);  // кнопки меню на месте
        tour.shot("menu_graph_curve");
        // «История» длиннее панели: листается, у замера — меры и параметры
        // (D-38).
        tour.click(center(core::mini_button(core::MiniButton::History)));
        ASSERT_GT(tour.profile().runs.size(), static_cast<std::size_t>(core::kHistoryRows));
        tour.key(core::Key::PageDown);
        ASSERT_GT(tour.menu().history_scroll(), 0);
        tour.shot("history_scrolled");
        tour.key(core::Key::Escape);

        tour.screens().shutdown();
        EXPECT_EQ(tour.screens().clipped_texts(), 0U) << "надписи не поместились — журнал теста";
        EXPECT_EQ(tour.screens().untranslated_texts(), 0U) << "надписи без перевода — журнал теста";
    }
    std::filesystem::remove_all(dir);
}

std::string test_name(const ::testing::TestParamInfo<Run>& info) {
    std::string name = run_name(info.param);
    std::erase(name, '_');
    name[0] = static_cast<char>(name[0] - 'a' + 'A');
    return name;
}

INSTANTIATE_TEST_SUITE_P(BothFonts, ScreensTest,
                         ::testing::Combine(::testing::Values(0, 1),
                                            ::testing::Values(core::kWindowWidth, 1000, kBigWindow),
                                            ::testing::Values(core::Lang::Ru)),
                         test_name);
INSTANTIATE_TEST_SUITE_P(English, ScreensTest,
                         ::testing::Values(Run{0, core::kWindowWidth, core::Lang::En},
                                           Run{1, core::kWindowWidth, core::Lang::En},
                                           Run{1, kBigWindow, core::Lang::En}),
                         test_name);

}  // namespace
}  // namespace aim::app
