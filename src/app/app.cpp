#include "app/app.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "app/player_files.h"
#include "app/screens.h"
#include "app/text.h"
#include "app/version.h"
#include "app/view.h"
#include "core/click_time.h"
#include "core/flow.h"
#include "core/frame_budget.h"
#include "core/lang.h"
#include "core/latency.h"
#include "core/menu.h"
#include "core/peek.h"
#include "core/profile.h"
#include "core/random.h"
#include "core/screen.h"
#include "core/time.h"
#include "core/tone.h"
#include "core/window_state.h"
#include "platform/clipboard.h"
#include "platform/display_timing.h"
#include "platform/raw_mouse.h"
#include "platform/single_instance.h"
#include "platform/sound.h"
#include "platform/storage.h"

namespace aim::app {

namespace {

using core::ClickTime;
using core::ClickTimer;
using core::ClickTimeSource;
using core::MouseButton;
using core::Nanoseconds;

constexpr const char* kWindowTitle = "DP AIM Trainer";
// Сырое нажатие и событие SDL приходят в разные потоки одновременно, и
// изредка событие разбирается раньше, чем поток сырого ввода поставил метку
// (под Wine — 2 клика из 300, метка позже на 0,1–0,9 мс). Тогда сырое нажатие
// ждём, но не дольше этого и пока оно ещё может попасть в окно сопоставления.
constexpr Nanoseconds kRawWaitNs = 2'000'000;
// Частота монитора неизвестна — кадр как у монитора 60 Гц (D-41).
constexpr float kFallbackRefreshHz = 60.0F;
// Окно не меньше половины 800×600 по каждой стороне: мельче надписи не
// прочесть (D-50).
constexpr int kMinWindowWidth = core::kWindowWidth / 2;
constexpr int kMinWindowHeight = core::kWindowHeight / 2;

std::optional<MouseButton> to_button(Uint8 sdl_button) {
    switch (sdl_button) {
        case SDL_BUTTON_LEFT: return MouseButton::Left;
        case SDL_BUTTON_MIDDLE: return MouseButton::Middle;
        case SDL_BUTTON_RIGHT: return MouseButton::Right;
        case SDL_BUTTON_X1: return MouseButton::X1;
        case SDL_BUTTON_X2: return MouseButton::X2;
        default: return std::nullopt;
    }
}

// Клавиши — по физическому положению (scancode): R и M работают и в
// русской раскладке.
std::optional<core::Key> to_key(SDL_Scancode scancode) {
    switch (scancode) {
        case SDL_SCANCODE_ESCAPE: return core::Key::Escape;
        case SDL_SCANCODE_SPACE: return core::Key::Space;
        case SDL_SCANCODE_R: return core::Key::R;
        case SDL_SCANCODE_M: return core::Key::M;
        case SDL_SCANCODE_UP: return core::Key::Up;
        case SDL_SCANCODE_DOWN: return core::Key::Down;
        case SDL_SCANCODE_PAGEUP: return core::Key::PageUp;
        case SDL_SCANCODE_PAGEDOWN: return core::Key::PageDown;
        case SDL_SCANCODE_RETURN:
        case SDL_SCANCODE_KP_ENTER: return core::Key::Enter;
        case SDL_SCANCODE_BACKSPACE: return core::Key::Backspace;
        // Окно «Код» (D-111).
        case SDL_SCANCODE_LEFT: return core::Key::Left;
        case SDL_SCANCODE_RIGHT: return core::Key::Right;
        case SDL_SCANCODE_HOME: return core::Key::Home;
        case SDL_SCANCODE_END: return core::Key::End;
        case SDL_SCANCODE_DELETE: return core::Key::Delete;
        case SDL_SCANCODE_TAB: return core::Key::Tab;
        default: return std::nullopt;
    }
}

// Буква сочетания правки с Ctrl (D-110, core/edit_menu.h) — по месту
// клавиши: Ctrl+Z работает и в русской раскладке.
std::optional<char> edit_letter(SDL_Scancode scancode) {
    switch (scancode) {
        case SDL_SCANCODE_A: return 'a';
        case SDL_SCANCODE_C: return 'c';
        case SDL_SCANCODE_V: return 'v';
        case SDL_SCANCODE_X: return 'x';
        case SDL_SCANCODE_Y: return 'y';
        case SDL_SCANCODE_Z: return 'z';
        default: return std::nullopt;
    }
}

std::string_view button_name(MouseButton button) {
    switch (button) {
        case MouseButton::Left: return "ЛКМ";     // не переводится
        case MouseButton::Middle: return "СКМ";   // не переводится
        case MouseButton::Right: return "ПКМ";    // не переводится
        case MouseButton::X1: return "кнопка 4";  // не переводится
        case MouseButton::X2: return "кнопка 5";  // не переводится
    }
    return "?";
}

// Заголовок окна — проверка D-24 у автора (docs/MANUAL_CHECKS.md, сценарий 21):
// откуда взято время клика и насколько от него отстоит метка события SDL.
std::string describe_click(MouseButton button, float x, float y, Nanoseconds event_time,
                           const ClickTime& click) {
    const std::string text =
        std::format("{} — {} ({:.0f}, {:.0f}): ", kWindowTitle, button_name(button), x, y);
    // Отладочный заголовок — не переводится (D-54).
    if (click.source == ClickTimeSource::Event) return text + "время из события SDL";
    const bool event_earlier = event_time <= click.time;
    const Nanoseconds gap = event_earlier ? click.time - event_time : event_time - click.time;
    // Не переводится.
    return text + std::format("время из сырого ввода, метка SDL {} на {:.1f} мс",
                              event_earlier ? "раньше" : "позже", core::to_ms(gap));
}

// Язык системы (D-54): первый из русского и английского в списке языков
// пользователя; нет списка — английский.
core::Lang system_language() {
    std::vector<std::string> codes;
    int count = 0;
    if (SDL_Locale** locales = SDL_GetPreferredLocales(&count)) {
        for (int i = 0; i < count; ++i)
            if (locales[i] != nullptr && locales[i]->language != nullptr)
                codes.emplace_back(locales[i]->language);
        SDL_free(reinterpret_cast<void*>(locales));
    }
    const std::vector<std::string_view> views(codes.begin(), codes.end());
    return core::system_lang(views);
}

// Масштаб монитора для окна при запуске (D-42): масштаб главного монитора,
// но окно не больше рабочей области; меньше 1 — не уменьшать.
float startup_scale() {
    const SDL_DisplayID display = SDL_GetPrimaryDisplay();
    float scale = SDL_GetDisplayContentScale(display);
    if (!(scale > 0.0F)) scale = 1.0F;
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(display, &usable) && usable.w > 0 && usable.h > 0) {
        const float fit_w = 0.95F * static_cast<float>(usable.w) / core::kWindowWidth;
        const float fit_h = 0.90F * static_cast<float>(usable.h) / core::kWindowHeight;
        scale = std::min({scale, fit_w, fit_h});
    }
    return std::max(scale, 1.0F);
}

// Период кадра — частота монитора, на котором окно (D-41).
Nanoseconds frame_period(SDL_Window* window, float& hz) {
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    hz = mode != nullptr && mode->refresh_rate > 0.0F ? mode->refresh_rate : kFallbackRefreshHz;
    return static_cast<Nanoseconds>(1e9 / static_cast<double>(hz));
}

bool save_screenshot(SDL_Renderer* renderer, const std::string& path) {
    SDL_Surface* frame = SDL_RenderReadPixels(renderer, nullptr);
    if (frame == nullptr) return false;
    const bool saved = SDL_SaveBMP(frame, path.c_str());
    SDL_DestroySurface(frame);
    return saved;
}

// Частота кадров для HUD: кадров за последнюю целую секунду.
class FpsCounter {
public:
    void frame(Nanoseconds now) {
        ++count_;
        if (now - since_ >= 1'000'000'000) {
            fps_ = count_;
            count_ = 0;
            since_ = now;
        }
    }
    [[nodiscard]] int fps() const { return fps_; }

private:
    Nanoseconds since_ = 0;
    int count_ = 0;
    int fps_ = 0;
};

// Окно и рендер SDL; с ними закрывается и SDL — последним.
struct SdlWindow {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;

    SdlWindow() = default;
    SdlWindow(const SdlWindow&) = delete;
    SdlWindow& operator=(const SdlWindow&) = delete;
    SdlWindow(SdlWindow&&) = delete;
    SdlWindow& operator=(SdlWindow&&) = delete;
    ~SdlWindow() {
        if (renderer != nullptr) SDL_DestroyRenderer(renderer);
        if (window != nullptr) SDL_DestroyWindow(window);
        SDL_Quit();
    }
};

// Папка по умолчанию и файлы игрока (D-30, D-33).
PlayerFiles open_files() {
    std::string problem;
    std::optional<platform::Storage> storage = platform::Storage::default_folder(problem);
    SDL_Log("папка по умолчанию: %s", storage ? storage->dir().c_str() : problem.c_str());
    return PlayerFiles(std::move(storage), problem);
}

// Язык — из aim_trainer.ini ещё до загрузки профиля: её уведомления (профиль
// не читается, папка недоступна) — на нём (D-54); первый запуск — язык
// системы.
core::Profile load_in_language(PlayerFiles& files, std::vector<std::string>& messages) {
    files.read_state();
    core::set_lang(files.language().value_or(system_language()));
    return files.load(messages);
}

// Программа в главном цикле: события, кадр, темп кадров.
class App {
public:
    App(const Options& options, SDL_Window* window, SDL_Renderer* renderer, Text& text,
        float scale);
    App(const App&) = delete;
    App& operator=(const App&) = delete;
    App(App&&) = delete;
    App& operator=(App&&) = delete;
    ~App() = default;

    /// Цикл до закрытия окна или --frames; код выхода.
    int loop();

private:
    /// Очередь SDL — в ввод кадра inputs_.
    void poll_events();
    /// Видеокарта потеряна (SDL_EVENT_RENDER_DEVICE_LOST) или текст после
    /// сброса не восстановился: окно с сообщением, выход.
    void device_lost(const std::string& why);
    /// Нажатие кнопки мыши: точка — в логических 800×600, время — D-24.
    void on_mouse_down(SDL_Event& event);
    /// F11: полный экран рабочего стола и обратно (D-50).
    void toggle_fullscreen();
    /// Замер здоровья (D-96): на время замера — во весь экран, после —
    /// обычное окно, если оно было обычным.
    void track_health_window();
    /// Ключ оборудования для серии «Здоровья» (D-88): система, монитор,
    /// частота, режим, сырой ввод, набор оборудования.
    [[nodiscard]] std::string health_key() const;
    /// Окно сменило размер в пикселях: раскладка и текст — по нему (D-50).
    void on_resized();
    /// Окно — как при прошлом закрытии (D-53), затем показать его.
    void restore_window();
    /// Окно сдвинули или сменили размер: обычное окно (не развёрнутое и не
    /// во весь экран) — запомнить.
    void track_window();
    /// Закрытие: окно — в aim_trainer.ini (D-53).
    void save_window();
    /// Сырые нажатия из потока — в сопоставление.
    void take_raw();
    /// Время щелчка: сырое нажатие той же кнопки рядом с меткой SDL; не
    /// пришло — ждать его не дольше kRawWaitNs (docs/ARCHITECTURE.md, §3).
    ClickTime click_time(MouseButton button, Nanoseconds event_time);
    /// 3D-замер (D-58): взгляд мышью — с отсчёта 3D-набора до конца замера;
    /// на каждом отсчёте — прямо; движение сырого ввода — в поворот.
    void update_look();
    /// Калибровка второй мышью (D-89): замер — со своим потоком сырого
    /// ввода; на экране замера отчёты мышей — ему, курсор скрыт.
    void update_sensor();
    /// Взгляд на момент нажатия: сырое нажатие знает своё движение.
    [[nodiscard]] core::View look_at_click(const ClickTime& click) const;
    /// Ввод, логика, отрисовка и показ кадра.
    void frame();
    /// Запас кадра в замере (D-41): работа кадра — от разбора событий до
    /// показа; по концу замера — сводка в журнал и, с --debug-title, в
    /// заголовок, с ней — вычет задержек замера (D-75).
    void track_budget(Nanoseconds frame_begin);
    /// Кадр показан в presented_at: его строки поля — в ожидание вывода, а
    /// вывод прежних кадров — замеру (D-75).
    void track_display(Nanoseconds frame_time, Nanoseconds presented_at);
    /// Вычет опроса мыши сейчас: полпериода по сырому вводу; нет — ноль
    /// (D-75).
    [[nodiscard]] Nanoseconds input_delay() const;
    /// В журнал — что программа видит из вывода кадра (D-75).
    void log_display() const;
    /// Следующий кадр — через период монитора от прошлого (D-41); отстали
    /// больше чем на кадр — не догонять пачкой.
    void pace();

    const Options& options_;
    SDL_Window* window_;
    SDL_Renderer* renderer_;
    Text& text_;
    platform::RawMouse raw_mouse_;
    platform::DisplayTiming display_;  // вывод кадра на экран (D-75)
    float hz_ = 0;
    Nanoseconds period_ = 0;
    bool health_window_ = false;  // замер здоровья шёл в прошлом кадре
    bool restore_window_ = false;  // до замера здоровья окно было обычным
    std::vector<std::string> messages_;  // для игрока при запуске
    PlayerFiles files_;
    core::Profile profile_;
    core::EngineRandom rng_;
    core::Menu menu_;
    core::Flow flow_;
    platform::Sound sound_;
    Screens screens_;
    ClickTimer clicks_;
    std::vector<core::RawPress> fresh_;
    std::vector<core::RawReport> reports_;  // отчёты мышей кадра (D-89)
    bool sensing_ = false;                  // экран замера второй мышью
    FpsCounter fps_;
    std::vector<core::Input> inputs_;
    bool running_ = true;
    int frame_ = 0;
    int status_ = 0;
    Nanoseconds next_frame_ = 0;
    core::FrameBudget budget_;  // работа кадров замера (D-41)
    bool measuring_ = false;
    core::Area windowed_;  // обычное окно: его место и размер пишутся при закрытии
    bool maximized_ = false;  // развёрнуто ли до сворачивания (save_window)
    // Взгляд 3D-замера (D-58): на Windows — из своего потока сырого ввода
    // (курсор скрыт и заперт в окне), иначе — режим relative SDL.
    bool looking_ = false;
    bool look_raw_ = false;
    core::View look_;
    core::RawMotion look_motion_;  // движение потока, уже ушедшее во взгляд
};

App::App(const Options& options, SDL_Window* window, SDL_Renderer* renderer, Text& text,
         float scale)
    : options_(options),
      window_(window),
      renderer_(renderer),
      text_(text),
      display_(window, renderer),
      period_(frame_period(window, hz_)),
      files_(open_files()),
      profile_(load_in_language(files_, messages_)),
      rng_(SDL_GetPerformanceCounter()),
      // Туториал — при запуске, если профиль его ещё не видел.
      menu_(profile_, files_.profile_number(), !profile_.tutorial_seen),
      flow_(profile_, rng_, menu_, core::engine_random, local_now),
      screens_(window, renderer, text, profile_, files_, rng_, menu_, sound_) {
    const std::string raw_state =
        raw_mouse_.active() ? "есть" : "нет — " + raw_mouse_.problem();  // не переводится
    SDL_Log("DP AIM Trainer, версия %.*s", static_cast<int>(kVersion.size()), kVersion.data());
    SDL_Log("SDL %d.%d.%d, рендер %s; сырой ввод мыши: %s; масштаб %.2f; монитор %.1f Гц",
            SDL_VERSIONNUM_MAJOR(SDL_GetVersion()), SDL_VERSIONNUM_MINOR(SDL_GetVersion()),
            SDL_VERSIONNUM_MICRO(SDL_GetVersion()), SDL_GetRendererName(renderer),
            raw_state.c_str(), static_cast<double>(scale), static_cast<double>(hz_));
    // Отладочный заголовок — не переводится.
    if (options.debug_title)
        SDL_SetWindowTitle(window,
                           std::format("{} — C++: сырой ввод мыши {}; вывод кадра {}", kWindowTitle,
                                       raw_state, display_.active() ? "есть" : "нет")
                               .c_str());
    if (files_.available()) SDL_Log("папка сохранений: %s", files_.folder().c_str());
    if (!sound_.active()) SDL_Log("звука нет: %s", sound_.problem().c_str());
    flow_.set_sound_ready(sound_.active());
    flow_.set_hardware(files_.current_hardware());
    // Язык — из aim_trainer.ini; первый запуск — язык системы, и он
    // записывается (D-54).
    const std::optional<core::Lang> saved = files_.language();
    core::set_lang(saved.value_or(system_language()));
    if (!saved) {
        std::string error;
        if (!files_.save_language(core::lang(), error))
            SDL_Log("язык не записан: %s", error.c_str());
    }
    SDL_Log("язык интерфейса: %.*s%s", static_cast<int>(core::lang_word(core::lang()).size()),
            core::lang_word(core::lang()).data(), saved ? "" : " (язык системы)");
    restore_window();
    // Окно — на записанном мониторе: его строки развёртки (D-75).
    display_.update_display();
    log_display();
    screens_.start(SDL_GetTicksNS());
    screens_.check_text(options.text_check);
    for (std::string& m : messages_)
        screens_.message(std::move(m));
    messages_.clear();
    next_frame_ = SDL_GetTicksNS();
}

int App::loop() {
    while (running_) {
        const Nanoseconds frame_begin = SDL_GetTicksNS();
        poll_events();
        frame();
        track_budget(frame_begin);
        pace();
    }
    screens_.shutdown();
    save_window();
    if (options_.text_check && screens_.clipped_texts() + screens_.untranslated_texts() > 0) {
        SDL_Log("не поместилось надписей: %zu, без перевода: %zu", screens_.clipped_texts(),
                screens_.untranslated_texts());
        if (status_ == 0) status_ = 3;
    }
    return status_;
}

void App::take_raw() {
    raw_mouse_.drain(fresh_);
    for (const auto& press : fresh_)
        clicks_.add(press);
    fresh_.clear();
}

ClickTime App::click_time(MouseButton button, Nanoseconds event_time) {
    take_raw();
    ClickTime click = clicks_.resolve(button, event_time);
    const Nanoseconds deadline =
        std::min(SDL_GetTicksNS() + kRawWaitNs, event_time + ClickTimer::kRawAfterEvent);
    for (Nanoseconds now = SDL_GetTicksNS();
         click.source == ClickTimeSource::Event && raw_mouse_.active() && now < deadline;
         now = SDL_GetTicksNS()) {
        raw_mouse_.wait_for_press(deadline - now);
        take_raw();
        click = clicks_.resolve(button, event_time);
    }
    return click;
}

void App::on_mouse_down(SDL_Event& event) {
    // Точка — в логических 800×600 (D-42).
    SDL_ConvertEventToRenderCoordinates(renderer_, &event);
    const std::optional<MouseButton> button = to_button(event.button.button);
    if (!button) return;
    // Касание и перо приходят как мышь, но сырого нажатия мыши у них нет
    // (D-24).
    const bool from_mouse =
        event.button.which != SDL_TOUCH_MOUSEID && event.button.which != SDL_PEN_MOUSEID;
    const ClickTime click =
        from_mouse ? click_time(*button, event.button.timestamp)
                   : ClickTime{event.button.timestamp, ClickTimeSource::Event, std::nullopt};
    if (options_.debug_title)
        SDL_SetWindowTitle(window_, describe_click(*button, event.button.x, event.button.y,
                                                   event.button.timestamp, click)
                                        .c_str());
    // 3D-замер: «точка» щелчка — взгляд (D-58).
    const core::View view = look_at_click(click);
    const core::Vec2 point =
        looking_ ? core::Vec2{view.yaw, view.pitch} : core::Vec2{event.button.x, event.button.y};
    inputs_.emplace_back(core::ClickInput{.button = *button,
                                          .position = point,
                                          .time = click.time,
                                          .raw = click.source == ClickTimeSource::RawInput});
}

core::View App::look_at_click(const ClickTime& click) const {
    if (!looking_ || !look_raw_) return look_;
    // Сырое нажатие несёт движение на свой момент; без него (не дождались)
    // — всё движение на момент разбора: ближе к правде, чем взгляд прошлого
    // кадра.
    const core::RawMotion m = click.motion.value_or(raw_mouse_.motion());
    return core::turned(look_, static_cast<double>(m.x - look_motion_.x),
                        static_cast<double>(m.y - look_motion_.y), profile_.settings.sensitivity);
}

void App::update_look() {
    // Уже на отсчёте: в первом кадре замера взгляд — не точка курсора.
    const core::Screen screen = flow_.screen();
    const bool peek = flow_.options().stimulus == core::Stimulus::Peek;
    const bool want = peek && (screen == core::Screen::Countdown || screen == core::Screen::Game);
    // На отсчёте сцены не видно: взгляд держится прямо, движение мыши не
    // копится — замер начинается лицом к укрытию.
    if (want && screen == core::Screen::Countdown) {
        look_ = {};
        look_motion_ = raw_mouse_.motion();
    }
    if (want != looking_) {
        looking_ = want;
        if (want) look_raw_ = raw_mouse_.active();
        if (look_raw_) {
            // Свой поток держит сырой ввод: relative SDL снял бы его (§10).
            if (want) {
                SDL_HideCursor();
            } else {
                SDL_ShowCursor();
            }
            SDL_SetWindowMouseGrab(window_, want);
        } else if (!SDL_SetWindowRelativeMouseMode(window_, want)) {
            SDL_Log("режим relative не %s: %s", want ? "включён" : "снят", SDL_GetError());
        }
    }
    if (looking_ && look_raw_) {
        const core::RawMotion m = raw_mouse_.motion();
        look_ =
            core::turned(look_, static_cast<double>(m.x - look_motion_.x),
                         static_cast<double>(m.y - look_motion_.y), profile_.settings.sensitivity);
        look_motion_ = m;
    }
}

void App::update_sensor() {
    menu_.set_sensor_available(raw_mouse_.active());
    // Ключ оборудования — подсказать новую серию «Здоровья» (D-88).
    if (menu_.panel() == core::Panel::Health) menu_.set_health_key(health_key());
    const bool sensing = flow_.screen() == core::Screen::Sensor;
    if (sensing != sensing_) {
        sensing_ = sensing;
        raw_mouse_.watch(sensing);
        // Курсор над полосами мешал бы датчику.
        if (sensing) {
            SDL_HideCursor();
        } else {
            SDL_ShowCursor();
        }
    }
    if (!sensing) return;
    reports_.clear();
    raw_mouse_.drain_reports(reports_);
    flow_.sensor_reports(reports_);
}

void App::toggle_fullscreen() {
    const bool full = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    if (!SDL_SetWindowFullscreen(window_, !full))
        SDL_Log("полный экран не %s: %s", full ? "снят" : "включён", SDL_GetError());
}

void App::track_health_window() {
    const bool health = flow_.health_running();
    if (health == health_window_) return;
    health_window_ = health;
    const bool full = (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0;
    if (health) {
        restore_window_ = !full;
        if (!full && !SDL_SetWindowFullscreen(window_, true))
            SDL_Log("полный экран для замера здоровья не включён: %s", SDL_GetError());
        return;
    }
    if (restore_window_ && full && !SDL_SetWindowFullscreen(window_, false))
        SDL_Log("полный экран после замера здоровья не снят: %s", SDL_GetError());
    restore_window_ = false;
}

std::string App::health_key() const {
    // Данные файла, не перевод: сравниваются целиком, чтобы подсказать
    // новую серию (D-88).
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window_);
    const char* name = SDL_GetDisplayName(display);
    const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(display);
    const std::optional<core::HardwareSet> set = files_.current_hardware();
    return std::format("{}; {}; {:.0f} Hz; {}x{}; raw {}; set {}", SDL_GetPlatform(),
                       name != nullptr ? name : "?", static_cast<double>(hz_),
                       mode != nullptr ? mode->w : 0, mode != nullptr ? mode->h : 0,
                       raw_mouse_.active() ? "yes" : "no", set ? set->name : "-");
}

void App::on_resized() {
    // Раскладку экрана ставит отрисовка (Screens::render); здесь — поле
    // окна для следующего замера (D-52). Посреди замера здоровья — помеха
    // (Q6, D-88).
    const core::Field field = window_field(window_, renderer_);
    flow_.set_field(field);
    flow_.health_disturbed(false, true);
    int w = 0;
    int h = 0;
    SDL_GetRenderOutputSize(renderer_, &w, &h);
    SDL_Log("окно %d×%d пикселей, поле замера %d×%d%s", w, h, field.w, field.h,
            (SDL_GetWindowFlags(window_) & SDL_WINDOW_FULLSCREEN) != 0 ? ", полный экран" : "");
}

void App::track_window() {
    // Флаги — нынешние, на момент разбора: размер во весь экран или
    // развёрнутого окна обычным не считается.
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
    if ((flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)) != 0)
        return;
    SDL_GetWindowPosition(window_, &windowed_.x, &windowed_.y);
    SDL_GetWindowSize(window_, &windowed_.w, &windowed_.h);
}

void App::restore_window() {
    track_window();  // окно как создано — на случай, если записанного нет
    if (const std::optional<core::WindowState>& saved = files_.window()) {
        // Рабочие области мониторов, главный — первым: окно с отключённого
        // монитора — по центру главного (D-53).
        std::vector<core::Area> displays;
        const SDL_DisplayID primary = SDL_GetPrimaryDisplay();
        int count = 0;
        if (SDL_DisplayID* ids = SDL_GetDisplays(&count)) {
            for (int i = 0; i < count; ++i) {
                SDL_Rect r{};
                if (!SDL_GetDisplayUsableBounds(ids[i], &r)) continue;
                const core::Area area{.x = r.x, .y = r.y, .w = r.w, .h = r.h};
                if (ids[i] == primary) {
                    displays.insert(displays.begin(), area);
                } else {
                    displays.push_back(area);
                }
            }
            SDL_free(ids);
        }
        // Рамка окна: заголовок должен остаться на мониторе. Окно уже
        // создано (скрытым) — Windows знает рамку; без неё — 0.
        core::Borders frame;
        if (!SDL_GetWindowBordersSize(window_, &frame.top, &frame.left, &frame.bottom,
                                      &frame.right))
            frame = {};
        if (const std::optional<core::Area> at = core::place_window(
                saved->window, displays, kMinWindowWidth, kMinWindowHeight, frame)) {
            if (*at != saved->window) SDL_Log("записанное окно не на месте — сдвинуто");
            SDL_SetWindowSize(window_, at->w, at->h);
            SDL_SetWindowPosition(window_, at->x, at->y);
            windowed_ = *at;
            if (saved->maximized) {
                SDL_MaximizeWindow(window_);
                maximized_ = true;
            }
            // Полный экран — на мониторе, где окно.
            if (saved->fullscreen) SDL_SetWindowFullscreen(window_, true);
        }
    }
    SDL_ShowWindow(window_);
    flow_.set_field(window_field(window_, renderer_));
}

void App::save_window() {
    // Свёрнутое окно SDL «развёрнутым» не считает (SDL_windowevents.c снимает
    // флаг при сворачивании): развёрнуто ли — по событиям до сворачивания.
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window_);
    const bool minimized = (flags & SDL_WINDOW_MINIMIZED) != 0;
    const core::WindowState state{
        .window = windowed_,
        .maximized = minimized ? maximized_ : (flags & SDL_WINDOW_MAXIMIZED) != 0,
        .fullscreen = (flags & SDL_WINDOW_FULLSCREEN) != 0};
    std::string error;
    if (!files_.save_window(state, error)) SDL_Log("окно не записано: %s", error.c_str());
}

void App::device_lost(const std::string& why) {
    // Рисовать нечем: сказать окном и закрыться, как по крестику окна, —
    // профиль и окно пишутся при выходе.
    SDL_Log("видеокарта недоступна: %s", why.c_str());
    const std::string text(core::tr("Видеокарта недоступна — программа закрывается"));
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kWindowTitle, text.c_str(), window_);
    running_ = false;
    status_ = 1;
}

void App::poll_events() {
    inputs_.clear();
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        switch (event.type) {
            case SDL_EVENT_QUIT: running_ = false; break;
            // Масштаб экрана меняет поле и без смены пикселей (развёрнутое
            // окно, полный экран): поле — пиксели / масштаб (D-52).
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
            case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED: on_resized(); break;
            case SDL_EVENT_WINDOW_MOVED:
            case SDL_EVENT_WINDOW_RESIZED: track_window(); break;
            // Развёрнуто ли — помнится и на время сворачивания (save_window).
            case SDL_EVENT_WINDOW_MAXIMIZED: maximized_ = true; break;
            // Фокус ушёл посреди замера здоровья — помеха (Q6, D-88).
            case SDL_EVENT_WINDOW_FOCUS_LOST: flow_.health_disturbed(true, false); break;
            case SDL_EVENT_WINDOW_RESTORED: maximized_ = false; break;
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
                // Другой монитор или режим — другая частота (D-41) и строки
                // развёртки (D-75).
                period_ = frame_period(window_, hz_);
                SDL_Log("монитор %.1f Гц", static_cast<double>(hz_));
                display_.update_display();
                log_display();
                break;
            case SDL_EVENT_MOUSE_MOTION:
                // Режим relative (без своего потока): xrel — отсчёты мыши без
                // масштаба системы (§10); события — по порядку с нажатиями.
                if (looking_ && !look_raw_)
                    look_ = core::turned(look_, static_cast<double>(event.motion.xrel),
                                         static_cast<double>(event.motion.yrel),
                                         profile_.settings.sensitivity);
                break;
            case SDL_EVENT_MOUSE_WHEEL: {
                // Целые щелчки, накопленные SDL (§10): сенсорная панель шлёт
                // доли щелчка, округлённые по одной они пропадали бы.
                auto y = static_cast<float>(event.wheel.integer_y);
                if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) y = -y;
                if (y != 0.0F)
                    inputs_.emplace_back(core::WheelInput{.y = y, .time = event.wheel.timestamp});
                break;
            }
            case SDL_EVENT_KEY_DOWN: {
                // Автоповтор — только у стрелок, страниц, Backspace и Delete:
                // справка листается, имя сценария стирается, курсор кода
                // идёт удержанием.
                const SDL_Scancode sc = event.key.scancode;
                const bool repeats = sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_DOWN ||
                                     sc == SDL_SCANCODE_LEFT || sc == SDL_SCANCODE_RIGHT ||
                                     sc == SDL_SCANCODE_PAGEUP || sc == SDL_SCANCODE_PAGEDOWN ||
                                     sc == SDL_SCANCODE_BACKSPACE || sc == SDL_SCANCODE_DELETE;
                if (event.key.repeat && !repeats) break;
                // F11 — окну, а не экранам: работает везде, и в замере.
                if (event.key.scancode == SDL_SCANCODE_F11) {
                    toggle_fullscreen();
                    break;
                }
                // Ctrl+V при вводе текста — вставка из буфера обмена текстом
                // (ключ API, D-98; §10). Сам знак Ctrl+V текстом не приходит.
                // У окна «Код» — своя команда «Вставить» (D-111).
                const bool ctrl = (event.key.mod & SDL_KMOD_CTRL) != 0;
                const bool shift = (event.key.mod & SDL_KMOD_SHIFT) != 0;
                if (event.key.scancode == SDL_SCANCODE_V && ctrl && SDL_TextInputActive(window_) &&
                    !menu_.code_focused()) {
                    std::string clip = platform::clipboard_text();
                    if (!clip.empty())
                        inputs_.emplace_back(
                            core::TextInput{.text = std::move(clip), .time = event.key.timestamp});
                    break;
                }
                // Ctrl + буква правки — сочетанием: «Конструктор» (D-110).
                if (const auto letter = edit_letter(event.key.scancode); letter && ctrl) {
                    inputs_.emplace_back(core::KeyInput{.key = core::Key::Shortcut,
                                                        .time = event.key.timestamp,
                                                        .letter = *letter,
                                                        .shift = shift,
                                                        .ctrl = true});
                    break;
                }
                if (const auto key = to_key(event.key.scancode))
                    inputs_.emplace_back(core::KeyInput{.key = *key,
                                                        .time = event.key.timestamp,
                                                        .letter = 0,
                                                        .shift = shift,
                                                        .ctrl = ctrl});
                break;
            }
            // Текст — только при включённом вводе текста: редактор
            // сценария (D-65, §10).
            case SDL_EVENT_TEXT_INPUT:
                inputs_.emplace_back(
                    core::TextInput{.text = event.text.text, .time = event.text.timestamp});
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: on_mouse_down(event); break;
            // Видеокарта сброшена (драйвер, TDR; Direct3D — §10): текстуры, и
            // знаки шрифта, пусты — текст заново; не вышло — как потеря.
            case SDL_EVENT_RENDER_DEVICE_RESET: {
                std::string problem;
                screens_.forget_textures();
                if (!text_.reset_device(problem)) device_lost(problem);
                break;
            }
            case SDL_EVENT_RENDER_DEVICE_LOST: device_lost(SDL_GetError()); break;
            default: break;
        }
    }
    take_raw();
}

void App::frame() {
    const Nanoseconds now = SDL_GetTicksNS();
    clicks_.forget_old(now);
    float wx = 0;
    float wy = 0;
    const SDL_MouseButtonFlags held = SDL_GetMouseState(&wx, &wy);
    float mx = wx;
    float my = wy;
    SDL_RenderCoordinatesFromWindow(renderer_, wx, wy, &mx, &my);
    const core::Vec2 mouse{mx, my};
    update_look();
    screens_.before_input(flow_, mouse, (held & SDL_BUTTON_LMASK) != 0, now);
    // Вычет опроса — по сырому вводу к началу замера (D-75).
    // Экран съёмки калибровки (D-89) вычитает опрос так же.
    if (flow_.screen() == core::Screen::Countdown || flow_.screen() == core::Screen::Shoot)
        flow_.set_input_delay(input_delay());
    if (flow_.screen() == core::Screen::Countdown && flow_.health_running())
        flow_.set_health_hardware(health_key(), raw_mouse_.active());
    flow_.input(inputs_, now);
    update_sensor();
    // У 3D-замера «курсор» кадра — взгляд (D-58), а клавиши хода — WASD,
    // Ctrl и Space по положению (D-60, D-68): состояние SDL — после событий кадра, при потере
    // фокуса оно сброшено (docs/ARCHITECTURE.md, §10).
    std::uint8_t walk = 0;
    if (looking_) {
        const bool* keys = SDL_GetKeyboardState(nullptr);
        if (keys[SDL_SCANCODE_W]) walk |= core::kWalkForward;
        if (keys[SDL_SCANCODE_S]) walk |= core::kWalkBack;
        if (keys[SDL_SCANCODE_A]) walk |= core::kWalkLeft;
        if (keys[SDL_SCANCODE_D]) walk |= core::kWalkRight;
        // Присед и прыжок (D-68).
        if (keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL]) walk |= core::kWalkCrouch;
        if (keys[SDL_SCANCODE_SPACE]) walk |= core::kWalkJump;
    }
    flow_.update(now, looking_ ? core::Vec2{look_.yaw, look_.pitch} : mouse, walk);
    // Замер на звук (D-85): тон сигнала — сразу после логики кадра, по
    // настоящим часам; устройство пропало — сигнал без звука и без вычета.
    // Забор тона потоком устройства — в вычет, когда стал известен.
    if (flow_.tone_due())
        flow_.tone_played(sound_.signal(core::kSignalBeep).value_or(SDL_GetTicksNS()));
    if (const std::optional<platform::Sound::Output> out = sound_.take_output())
        flow_.tone_output(out->put_at, out->out_at);
    screens_.after_update(flow_, mouse, now);
    track_health_window();
    screens_.render(flow_, mouse, fps_.fps(), now);
    ++frame_;
    const bool last = options_.frames > 0 && frame_ >= options_.frames;
    if (last && !options_.screenshot.empty() && !save_screenshot(renderer_, options_.screenshot)) {
        SDL_Log("снимок кадра не записан: %s", SDL_GetError());
        status_ = 1;
    }
    SDL_RenderPresent(renderer_);
    // Кадр нарисован на момент now и показан сейчас: отсюда реакция (D-12).
    // Метка — сразу за показом, уборка кэша надписей — после неё.
    const Nanoseconds presented_at = SDL_GetTicksNS();
    flow_.frame_presented(now, presented_at);
    track_display(now, presented_at);
    text_.end_frame();
    fps_.frame(now);
    // Выход из меню, подтверждённый Enter (D-62), — как по крестику окна:
    // окно и профиль пишутся при закрытии.
    if (last || screens_.quit_requested()) running_ = false;
}

void App::track_budget(Nanoseconds frame_begin) {
    const bool in_run = flow_.screen() == core::Screen::Game;
    if (in_run && !measuring_) budget_.start(period_);
    if (in_run) budget_.add(SDL_GetTicksNS() - frame_begin);
    // Замер здоровья окончен: доля кадров сверх запаса — в его сессию (Q4,
    // D-88), сессия — в файл.
    if (!in_run && measuring_) {
        if (std::optional<core::HealthSession> s = flow_.take_health()) {
            const core::FrameBudgetReport r = budget_.report();
            s->slow_frames_pct = r.frames > 0 ? 100.0 * static_cast<double>(r.over_half) /
                                                    static_cast<double>(r.frames)
                                              : 0.0;
            screens_.health_finished(std::move(*s));
        }
    }
    if (!in_run && measuring_ && !budget_.empty()) {
        std::string report = core::describe(budget_.report());
        if (const auto& run = flow_.last_run()) {
            const core::GameSummary& s = run->record.summary;
            report +=
                "; " + core::describe_deduction(s.display_ms, s.display_hits, s.hits, s.input_ms,
                                                s.options.stimulus == core::Stimulus::Sound);
        }
        SDL_Log("%s", report.c_str());
        if (options_.debug_title)
            SDL_SetWindowTitle(window_, std::format("{} — {}", kWindowTitle, report).c_str());
    }
    measuring_ = in_run;
}

void App::track_display(Nanoseconds frame_time, Nanoseconds presented_at) {
    // Строка поля замера в пикселях окна: рендер — в логических пикселях
    // поля (D-52), окно — в своих единицах, пиксели — по плотности.
    float x = 0;
    float top = 0;
    float below = 0;
    SDL_RenderCoordinatesToWindow(renderer_, 0, 0, &x, &top);
    SDL_RenderCoordinatesToWindow(renderer_, 0, 1, &x, &below);
    const double density = SDL_GetWindowPixelDensity(window_);
    display_.presented(presented_at, top * density, (below - top) * density);
    for (const core::FrameDisplay& d : display_.poll())
        flow_.frame_displayed(frame_time, d);
}

Nanoseconds App::input_delay() const {
    if (!raw_mouse_.active()) return 0;
    const std::optional<Nanoseconds> period = raw_mouse_.polling_period();
    return period ? core::polling_delay(*period) : 0;
}

void App::log_display() const {
    const core::Scanout scan = display_.scanout();
    const std::string problem = display_.problem();
    // Журнал — не переводится.
    SDL_Log("вывод кадра: %s; развёртка: %d строк, видимых %d, период %.3f мс%s%s",
            display_.active() ? "статистика DXGI" : "не меряется", scan.total_rows,
            scan.active_rows, core::to_ms(scan.period), problem.empty() ? "" : " — ",
            problem.c_str());
}

void App::pace() {
    next_frame_ += period_;
    const Nanoseconds after = SDL_GetTicksNS();
    if (after < next_frame_) {
        SDL_DelayPrecise(next_frame_ - after);
    } else if (after - next_frame_ > period_) {
        next_frame_ = after;
    }
}

}  // namespace

std::optional<Options> parse_options(int argc, char* argv[]) {
    Options options;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--frames" && i + 1 < argc) {
            const std::string_view value = argv[++i];
            const auto [end, error] =
                std::from_chars(value.data(), value.data() + value.size(), options.frames);
            if (error != std::errc{} || end != value.data() + value.size() || options.frames < 1) {
                return std::nullopt;
            }
        } else if (arg == "--screenshot" && i + 1 < argc) {
            options.screenshot = argv[++i];
        } else if (arg == "--debug-title") {
            options.debug_title = true;
        } else if (arg == "--text-check") {
            options.text_check = true;
        } else {
            return std::nullopt;
        }
    }
    return options;
}

int run(const Options& options) {
    SDL_SetAppMetadata(kWindowTitle, nullptr, "io.github.dpsmpx.aimtrainer");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        SDL_Log("SDL_Init: %s", SDL_GetError());
        return 1;
    }
    SdlWindow sdl;
    // Одна копия на папку по умолчанию (D-49): вторая поднимает окно первой
    // и закрывается.
    std::string folder_problem;
    std::optional<platform::SingleInstance> instance;
    if (const std::optional<platform::Storage> home =
            platform::Storage::default_folder(folder_problem)) {
        instance.emplace(home->dir());
        if (instance->state() == platform::SingleInstance::State::Busy) {
            SDL_Log("программа уже запущена с папкой %s — её окно вперёд", home->dir().c_str());
            platform::SingleInstance::raise_other(kWindowTitle);
            return 0;
        }
        if (instance->state() == platform::SingleInstance::State::Unknown)
            SDL_Log("одна копия программы не проверена: %s", instance->problem().c_str());
    }
    const float scale = startup_scale();
    const auto scaled = [&](int v) {
        return static_cast<int>(std::lround(static_cast<float>(v) * scale));
    };
    // Скрытым: место и размер — как при прошлом закрытии (App::restore_window).
    if (!SDL_CreateWindowAndRenderer(
            kWindowTitle, scaled(core::kWindowWidth), scaled(core::kWindowHeight),
            SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN, &sdl.window, &sdl.renderer)) {
        SDL_Log("SDL_CreateWindowAndRenderer: %s", SDL_GetError());
        return 1;
    }
    SDL_SetWindowMinimumSize(sdl.window, kMinWindowWidth, kMinWindowHeight);
    SDL_SetRenderDrawBlendMode(sdl.renderer, SDL_BLENDMODE_BLEND);
    // Сообщение до профиля (нет шрифта) — на языке системы (D-54).
    core::set_lang(system_language());
    std::string font_problem;
    // Знаки шрифта — текстуры рендера: текст закрывается раньше окна.
    std::unique_ptr<Text> text = Text::open(sdl.renderer, font_problem);
    if (!text) {
        // Без шрифта программе нечего показать (D-31): сказать и выйти.
        SDL_Log("%s", font_problem.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kWindowTitle, font_problem.c_str(),
                                 sdl.window);
        return 1;
    }
    // Рисуется логическое 800×600; масштаб — у рендера, у текста — свой.
    fit_view(sdl.renderer, *text);
    App app(options, sdl.window, sdl.renderer, *text, scale);
    return app.loop();
}

}  // namespace aim::app
