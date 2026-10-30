#include "app/screens.h"

#include <algorithm>
#include <cstddef>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "app/game_view.h"
#include "app/view.h"
#include "core/lang.h"
#include "core/overload.h"
#include "core/palette.h"
#include "core/rounding.h"
#include "core/rules.h"
#include "core/theme.h"
#include "platform/clipboard.h"

namespace aim::app {

Screens::Screens(SDL_Window* window, SDL_Renderer* renderer, Text& text, core::Profile& profile,
                 PlayerFiles& files, core::Random& rng, core::Menu& menu, platform::Sound& sound)
    : window_(window),
      text_(text),
      canvas_(renderer, text),
      profile_(profile),
      files_(files),
      rng_(rng),
      menu_(menu),
      sound_(sound) {
    // У каких замеров страницы сценария есть реплей — знают файлы (D-95).
    menu_.set_replay_shelf(&files_);
    // Нейросеть (D-98): настройки компьютера; ключ — когда откроют её вид.
    menu_.ai().set_settings(files_.ai());
    // «Конструктор» (D-110): раскладка — у компьютера; ширина подписей —
    // шрифтом холста.
    menu_.studio().set_layout(files_.dock().value_or(core::default_dock_layout()));
    menu_.studio().set_measure([this](std::string_view s) { return canvas_.text_width(s, kText); });
    // Окно «Код» (D-111): буфер обмена системы.
    menu_.studio().set_clipboard({.text = [] { return platform::clipboard_text(); },
                                  .set_text =
                                      [this](std::string_view s) {
                                          std::string error;
                                          if (!platform::set_clipboard_text(s, error))
                                              message(core::trf("Буфер обмена: {}", error));
                                      }});
}

void Screens::shutdown() {
    in_run_ = false;
    if (save_pending_) save();
}

void Screens::start(core::Nanoseconds now) {
    menu_.enter(now);
    menu_view_.enter(rng_, now);
}

const core::Theme& Screens::theme() {
    // Редактор открыт — его цвета на всех экранах сразу (D-51).
    if (menu_.panel() == core::Panel::ThemeEditor) return menu_.theme_editor().theme();
    const std::string& name = profile_.settings.theme;
    std::string key = files_.folder() + '\n' + name;
    if (key == theme_for_) return theme_;
    theme_for_ = std::move(key);
    const core::BuiltinTheme& fallback = core::kThemes.front();
    if (const core::BuiltinTheme* b = core::builtin_theme(name)) {
        theme_ = b->theme;
        return theme_;
    }
    const std::optional<std::string> text = files_.read_theme(name);
    if (!text) {
        theme_ = fallback.theme;
        message(core::trf("Тема «{}» не найдена — «{}»", name, core::tr(fallback.name)));
        return theme_;
    }
    const core::ParsedTheme parsed = core::read_theme(*text);
    theme_ = parsed.theme;
    if (parsed.bad_lines > 0)
        message(core::trf("Тема «{}»: неверных строк — {}", name, parsed.bad_lines));
    return theme_;
}

void Screens::edit_theme() {
    const std::string name = profile_.settings.theme;
    const core::Theme current = theme();
    // Встроенная тема не меняется: правка запишется новой темой игрока.
    if (const core::BuiltinTheme* b = core::builtin_theme(name)) {
        menu_.open_theme_editor(current, std::string(b->id), core::free_theme_name(files_.themes()),
                                true);
        return;
    }
    const std::optional<std::string> text = files_.read_theme(name);
    menu_.open_theme_editor(current, text ? core::read_theme(*text).base : std::string("dark"),
                            name, !text);
}

void Screens::save_theme(const core::SaveTheme& t) {
    std::string error;
    if (!files_.save_theme(t.name, core::write_theme_file(t.theme, t.base, platform::kNewline),
                           error)) {
        message(core::trf("Тема не записана: {}", error));
        return;
    }
    profile_.settings.theme = t.name;
    theme_for_.clear();  // тот же файл с новыми цветами — перечитать
    menu_.theme_saved();
    message(core::trf("Тема «{}» записана", t.name));
    save();
}

void Screens::save() {
    if (in_run_) {
        save_pending_ = true;
        return;
    }
    save_pending_ = false;
    std::string error;
    if (!files_.save(profile_, error)) message(core::trf("Профиль не записан: {}", error));
}

void Screens::play(core::Beep beep) {
    if (profile_.settings.sound) sound_.beep(beep);
}

void Screens::take_folder_choice() {
    const std::optional<platform::FolderChoice> choice = folder_picker_.take();
    if (!choice) return;
    if (!choice->error.empty()) {
        message(core::trf("Выбор папки недоступен: {}", choice->error));
        return;
    }
    if (choice->path.empty()) return;  // отмена
    // Несохранённое (переключатель эффектов) — в прежнюю папку до копирования.
    save();
    std::vector<std::string> messages;
    if (std::optional<core::Profile> moved =
            files_.change_folder(choice->path, local_now(), messages)) {
        profile_ = *moved;
        menu_.set_profile_number(files_.profile_number());
    }
    for (std::string& m : messages)
        message(std::move(m));
}

void Screens::take_video_choice() {
    const std::optional<platform::FolderChoice> choice = video_picker_.take();
    if (!choice) return;
    if (!choice->error.empty()) {
        message(core::trf("Выбор файла недоступен: {}", choice->error));
        return;
    }
    if (!choice->path.empty()) menu_.ai().video_chosen(choice->path);
}

void Screens::take_import_choice() {
    const std::optional<platform::FolderChoice> choice = import_picker_.take();
    if (!choice) return;
    if (!choice->error.empty()) {
        message(core::trf("Выбор файла недоступен: {}", choice->error));
        return;
    }
    if (choice->path.empty()) return;  // отмена
    std::string error;
    const std::optional<core::ScenarioCode> file = PlayerFiles::read_import(choice->path, error);
    if (!file) {
        message(core::trf("Сценарий не импортирован: {}", error));
        return;
    }
    core::Scenario scenario = core::imported_scenario(*file, profile_.scenarios);
    const std::string name = scenario.name;
    if (!menu_.import_scenario(std::move(scenario))) {
        message(core::trf("Сценарий не импортирован: в списке уже {}", core::kMaxScenarios));
        return;
    }
    message(file->reset.empty()
                ? core::trf("Сценарий «{}» импортирован", name)
                : core::trf("Сценарий «{}» импортирован, неверных значений сброшено — {}", name,
                            file->reset.size()));
}

void Screens::before_input(const core::Flow& flow, core::Vec2 mouse, bool left_held,
                           core::Nanoseconds now) {
    if (flow.screen() != core::Screen::Menu) return;
    // «Конструктор» — во всё окно (D-52, D-110).
    menu_.set_field(flow.window_field());
    if (menu_.panel() == core::Panel::Studio) {
        // Мера кода — моноширинным шрифтом при любой настройке «Шрифт»
        // (D-111): ширина знака — по строке из многих знаков.
        constexpr int kProbe = 64;
        const Family family = canvas_.family();
        canvas_.set_family(Family::Mono);
        const int probe = canvas_.text_width(std::string(kProbe, 'M'), kText) - 1;
        const int line = canvas_.line_height(kText);
        canvas_.set_family(family);
        menu_.studio().set_code_metrics(
            {.char_width = static_cast<double>(probe) / kProbe, .line_height = line});
    }
    menu_.hover(mouse, now);
    menu_.drag(mouse, left_held);
    // «Здоровье» (D-88): неделя оценки — от сегодняшнего дня.
    if (menu_.panel() == core::Panel::Health) menu_.set_today(local_now());
}

void Screens::screen_changed(const core::ScreenChanged& s, core::Nanoseconds now) {
    // Замер кончился — отложенная запись профиля (AUD-40).
    in_run_ = s.to == core::Screen::Game;
    if (!in_run_ && save_pending_) save();
    if (s.to == core::Screen::Menu) {
        menu_.enter(now);
        menu_view_.enter(rng_, now);
    } else if (s.to == core::Screen::Game || s.to == core::Screen::Replay) {
        // Новый замер: эффекты и след — заново.
        effects_.clear();
        trail_.clear();
    } else if (s.to == core::Screen::GameOver && s.from == core::Screen::Game) {
        // Конец замера; возврат из реплея на итог — молча.
        play(core::kGameOverBeep);
    }
}

void Screens::game_event(const core::GameEvent& g, core::Stimulus stimulus, core::Field field,
                         const core::Theme& th, bool replay, core::Nanoseconds now) {
    show_event(effects_, g, stimulus, field, th, rng_, now);
    switch (g.kind) {
        case core::GameEventKind::Hit:
        case core::GameEventKind::Tracked: play(core::kHitBeep); break;
        case core::GameEventKind::FalseStart:
        case core::GameEventKind::Miss: play(core::kMissBeep); break;
        // Тон сигнала замера на звук (D-85) в замере подаёт программа сама
        // (App::frame); в реплее — здесь. Это стимул: звучит и при «Звук: OFF».
        case core::GameEventKind::Tone:
            if (replay) sound_.beep(core::kSignalBeep);
            break;
        // Шаги признака 3D (D-86) — со стороны выхода; тоже признак: звучат
        // и при «Звук: OFF», в замере и в реплее.
        case core::GameEventKind::Cue: sound_.steps(g.pan); break;
        // Подрыв — итогом «ПОДРЫВ!» и звуком конца (D-48).
        case core::GameEventKind::Bomb:
        case core::GameEventKind::Expired: break;
    }
}

void Screens::health_finished(core::HealthSession session) {
    std::string error;
    if (!files_.log_health(session, error))
        message(core::trf("Замер здоровья не записан: {}", error));
    profile_.health.push_back(std::move(session));
    // Оценка новой сессии — сразу: «Здоровье» открыто с ней.
    menu_.set_today(local_now());
    menu_.open_health();
}

void Screens::run_finished(const core::RunFinished& run) {
    std::string error;
    if (!files_.log_run(run.record, error))
        message(core::trf("Замер не записан в историю: {}", error));
    // Реплей замера — в каталог сценария, которым играли; лучший замер
    // набора — реплеем рекорда вместо прежнего (D-39, D-87, D-95).
    if (run.replay &&
        !files_.save_run(*run.replay, profile_, menu_.run_scenario(), run.new_best, error))
        message(core::trf("Реплей не записан: {}", error));
    save();
}

void Screens::scenario_finished(const core::ScenarioFinished& done) {
    // Этапы уже записаны замерами; здесь — итог прохождения (D-97).
    core::ScenarioTotal total =
        core::scenario_total(done.plan, done.runs, done.stages_passed, done.passed);
    total.when = local_now();
    total.scenario = menu_.run_scenario().value_or(0);
    profile_.scenario_runs.push_back(total);
    const std::optional<std::size_t> best =
        core::scenario_record(profile_.scenario_runs, total.key);
    // У сценария с «Усложнять» рекорда сценария нет (D-100).
    scenario_record_ =
        !core::has_adaptation(done.plan) && best && *best + 1 == profile_.scenario_runs.size();
    std::string error;
    if (!files_.log_scenario_run(total, error))
        message(core::trf("Итог сценария не записан: {}", error));
}

void Screens::menu_request(const core::MenuRequest& r, core::Flow& flow, core::Nanoseconds now) {
    std::visit(
        core::Overload{
            [&](const core::SaveProfile&) { save(); },
            [&](const core::SwitchProfile& s) {
                std::vector<std::string> messages;
                profile_ = files_.open(s.number, messages);
                menu_.set_profile_number(files_.profile_number());
                for (std::string& m : messages)
                    message(std::move(m));
            },
            [&](const core::ExportHistory&) {
                std::string name;
                std::string error;
                if (files_.export_history(local_now(), name, error))
                    message(core::trf("CSV экспортирован: {}", name));
                else
                    message(core::trf("Ошибка экспорта: {}", error));
            },
            [&](const core::OpenDataFolder&) {
                std::string error;
                if (!platform::open_folder(files_.folder(), error))
                    message(core::trf("Папка не открылась: {}", error));
            },
            [&](const core::ChooseDataFolder&) { folder_picker_.show(window_, files_.folder()); },
            [&](const core::ImportScenario&) {
                import_picker_.show_file(window_, files_.folder());
            },
            [&](const core::ExportScenario& e) {
                // Экспорт — свой сценарий (D-109).
                const core::Scenario* s = core::find_scenario(profile_, e.scenario);
                if (s == nullptr || s->id <= 0) return;
                std::string name;
                std::string error;
                if (files_.export_scenario(*s, local_now(), name, error))
                    message(core::trf("Сценарий экспортирован: {}", name));
                else
                    message(core::trf("Ошибка экспорта: {}", error));
            },
            [&](const core::NextTheme&) {
                profile_.settings.theme =
                    core::next_theme(profile_.settings.theme, files_.themes());
                save();
            },
            [&](const core::EditTheme&) { edit_theme(); },
            [&](const core::NextLanguage&) {
                const core::Lang next =
                    core::lang() == core::Lang::Ru ? core::Lang::En : core::Lang::Ru;
                core::set_lang(next);
                std::string error;
                if (!files_.save_language(next, error))
                    message(core::trf("Язык не записан: {}", error));
            },
            [&](const core::SaveTheme& t) { save_theme(t); },
            // Наборы оборудования (D-89) — у компьютера: aim_trainer.ini;
            // замер берёт выбранный при начале.
            [&](const core::StartShoot&) { flow.start_shoot(); },
            [&](const core::StartHealth& h) { flow.start_health(h.protocol, h.survey, now); },
            // Нейросеть (D-98): разговор — по кадрам в ai_session_.
            [&](const core::AiSend& a) { ai_session_.send(a, local_now()); },
            [&](const core::AiCancel&) { ai_session_.cancel(); },
            [&](const core::AiCheck& a) { ai_session_.check(a, local_now()); },
            [&](const core::AiSaveKey& k) {
                std::string error;
                if (!keys_.save(core::provider_word(k.provider), k.key, error) && !error.empty())
                    message(core::trf("Ключ API: {}", error));
                ai_key_for_.reset();
            },
            [&](const core::SyntaxCopied&) {
                message(
                    std::string(core::tr("Синтаксис для ИИ — в буфере обмена: вставьте его в "
                                         "разговор с нейросетью")));
            },
            [&](const core::SaveDock& d) {
                std::string error;
                if (!files_.save_dock(d.layout, error))
                    message(core::trf("Раскладка окон не записана: {}", error));
            },
            [&](const core::SaveAi& a) {
                // Расход ведёт разговор (ai_session_), остальное — панель.
                core::AiSettings s = a.settings;
                s.usage = files_.ai().usage;
                std::string error;
                if (!files_.save_ai(s, error))
                    message(core::trf("Настройки нейросети не записаны: {}", error));
                ai_key_for_.reset();
            },
            // Запись игры (D-99): диалог файла и ffmpeg — по кадрам в
            // video_session_.
            [&](const core::VideoPick& v) {
                std::string start = v.start;
                if (const char* videos = SDL_GetUserFolder(SDL_FOLDER_VIDEOS);
                    start.empty() && videos != nullptr)
                    start = videos;
                video_picker_.show_video(window_, start);
            },
            [&](const core::VideoProbe& v) { video_session_.probe(v); },
            [&](const core::VideoThumb& v) { video_session_.thumb(v); },
            [&](const core::FfmpegCheck& c) { video_session_.check(c); },
            [&](const core::StartSensor&) { flow.start_sensor(); },
            [&](const core::NextHardware&) {
                std::string error;
                if (!files_.next_hardware(error))
                    message(core::trf("Набор оборудования не записан: {}", error));
                flow.set_hardware(files_.current_hardware());
            },
            [&](const core::SaveHardware& h) {
                core::HardwareSet set = h.set;
                const core::LocalTime t = local_now();
                set.date = {.year = t.year, .month = t.month, .day = t.day};
                std::string error;
                if (files_.add_hardware(set, error))
                    message(core::trf("Набор «{}» записан и выбран", set.name));
                else
                    message(core::trf("Набор оборудования не записан: {}", error));
                flow.set_hardware(files_.current_hardware());
            },
            // Выход (D-62): программа закрывается, как по крестику окна.
            [&](const core::Quit&) { quit_requested_ = true; },
            [&](const core::PlayReplay& p) {
                std::string error;
                std::optional<core::Replay> replay = files_.load_record(profile_, p.options, error);
                if (!replay) {
                    message(error);
                    return;
                }
                flow.start_replay(std::make_shared<const core::Replay>(std::move(*replay)), now);
            },
            // Реплеи сценария на его странице (D-87, D-95).
            [&](const core::PlayRunReplay& p) {
                std::string error;
                std::optional<core::Replay> replay = files_.load_run(p.scenario, p.when, error);
                if (!replay) {
                    message(error);
                    return;
                }
                flow.start_replay(std::make_shared<const core::Replay>(std::move(*replay)), now);
            },
            [&](const core::ToggleFavorite& t) {
                std::string error;
                if (!files_.toggle_favorite(t.scenario, t.when, t.keep, error))
                    message(core::trf("Избранное не отмечено: {}", error));
            },
            [&](const core::KeepReplays& k) {
                std::string error;
                if (!files_.keep_last(k.scenario, k.keep, error))
                    message(core::trf("Лишние реплеи не удалены: {}", error));
            },
            [&](const core::ScenarioChanged& c) {
                for (const core::MeasureOptions& old : c.gone) {
                    std::string error;
                    if (!files_.scenario_changed(profile_, c.scenario, old, error))
                        message(
                            core::trf("Реплей рекорда прежних параметров не перенесён: {}", error));
                }
            },
            [&](const core::ScenarioDeleted& d) {
                std::string error;
                if (!files_.delete_scenario(d.scenario, error))
                    message(core::trf("Реплеи сценария не удалены: {}", error));
            },
        },
        r);
}

void Screens::after_update(core::Flow& flow, core::Vec2 mouse, core::Nanoseconds now) {
    const core::Theme& th = theme();
    // Без интерфейса замера — без надписей эффектов; реплей — как был (D-45).
    effects_.show_text(profile_.settings.hud || flow.screen() != core::Screen::Game);
    const core::Stimulus stimulus = flow.options().stimulus;
    const bool replay = flow.screen() == core::Screen::Replay;
    const core::Field field = flow.field().value_or(core::Field{});
    for (const core::FlowEvent& e : flow.take_events()) {
        std::visit(
            core::Overload{
                [&](const core::ScreenChanged& s) { screen_changed(s, now); },
                [&](const core::GameEvent& g) { game_event(g, stimulus, field, th, replay, now); },
                // Съёмка калибровки окончена (D-89): вспышки — в калибровку.
                [&](const core::ShootFinished& s) { menu_.set_shots(s.visible); },
                [&](const core::SensorFinished& s) {
                    menu_.set_sensor_result(s.correction, s.seen, s.flips);
                },
                [&](const core::SoundMissing&) {
                    message(std::string(
                        core::tr("Нет устройства вывода звука — замер на звук не начат")));
                },
                [&](const core::AchievementUnlocked& a) {
                    message(core::trf(
                        "Достижение: {}",
                        core::tr(core::kAchievements.at(static_cast<std::size_t>(a.id)).name)));
                    // Посреди замера — запись по его концу (AUD-40).
                    save();
                },
                [&](const core::RunFinished& run) { run_finished(run); },
                [&](const core::ScenarioFinished& done) { scenario_finished(done); },
            },
            e);
    }
    for (const core::MenuRequest& r : menu_.take_requests())
        menu_request(r, flow, now);
    // Задачи ffmpeg записи (D-99) — итог панели, когда готов.
    video_session_.update(menu_.ai());
    // Разговор с нейросетью идёт и в замере: ответ ждёт панель редактора.
    if (ai_session_.busy()) {
        std::vector<std::string> messages;
        ai_session_.update(menu_.ai(), local_now(), messages);
        for (std::string& m : messages)
            message(std::move(m));
    }
    // Ключ и расход за сегодня — когда открыт вид нейросети: системное
    // хранилище не спрашивается при запуске.
    if (flow.screen() == core::Screen::Menu && menu_.ai_shown()) {
        const core::Provider p = menu_.ai().settings().provider;
        if (ai_key_for_ != p) {
            menu_.ai().set_key_state(ai_session_.key_state(p));
            core::AiUsage usage = files_.ai().usage;
            core::roll_day(usage, local_now());
            menu_.ai().set_usage(usage);
            ai_key_for_ = p;
        }
    }
    // Ответ диалога папки посреди замера ждёт его конца: копирование и
    // запись файлов — не в кадре замера (AUD-40, D-41). На Linux диалог не
    // модальный — замер можно начать, пока он открыт.
    if (!in_run_) {
        take_folder_choice();
        take_import_choice();
        take_video_choice();
    }
    // Ввод текста системы — только пока открыт редактор сценария (D-65): с
    // ним SDL шлёт набранный текст, а на Windows включает IME (§10).
    const bool text_wanted = flow.screen() == core::Screen::Menu && menu_.wants_text();
    if (text_wanted != SDL_TextInputActive(window_)) {
        if (text_wanted)
            SDL_StartTextInput(window_);
        else
            SDL_StopTextInput(window_);
    }
    switch (flow.screen()) {
        case core::Screen::Menu: menu_view_.update(now, menu_, theme()); break;
        case core::Screen::Game:
            trail_.add(core::round_half_even(mouse.x), core::round_half_even(mouse.y));
            break;
        case core::Screen::Replay:
            // След — курсора игрока из записи.
            if (const core::ReplayPlayer* r = flow.replay())
                trail_.add(core::round_half_even(r->cursor().x),
                           core::round_half_even(r->cursor().y));
            break;
        case core::Screen::Countdown:
        case core::Screen::GameOver:
        case core::Screen::ScenarioOver:
        case core::Screen::Shoot:
        case core::Screen::Sensor: break;
    }
}

void Screens::render(const core::Flow& flow, core::Vec2 mouse, int fps, core::Nanoseconds now) {
    const core::Theme& th = theme();
    canvas_.set_family(profile_.settings.font == 1 ? Family::Mono : Family::Condensed);
    // Раскладка экрана (D-52): отсчёт, замер и реплей — поле замера, меню и
    // итог — 800×600; окно могло смениться — по нему.
    const core::Field field = flow.field().value_or(core::Field{});
    fit_view(canvas_.renderer(), text_, field);
    switch (flow.screen()) {
        case core::Screen::Menu:
            menu_view_.render(canvas_, toasts_, th, menu_, profile_, files_, mouse, now);
            break;
        case core::Screen::Countdown:
            render_countdown(canvas_, th, flow, core::run_title(profile_, flow.options()), now);
            break;
        case core::Screen::Game:
            if (const core::Game* g = flow.game()) {
                const bool hud = profile_.settings.hud;
                render_game(canvas_, th, *g, effects_, trail_, fps, now, hud,
                            profile_.settings.textures);
                // Замер здоровья — без уведомлений поверх поля (D-96).
                if (hud && !g->health()) toasts_.render(canvas_, th, now, field.w);
            }
            break;
        case core::Screen::GameOver:
            if (const core::Game* g = flow.game()) {
                render_game_over(canvas_, th, *g, flow, profile_, mouse, now);
                toasts_.render(canvas_, th, now);
            }
            break;
        case core::Screen::ScenarioOver:
            if (const core::ScenarioRun* run = flow.scenario();
                run != nullptr && !profile_.scenario_runs.empty()) {
                render_scenario_over(canvas_, th, *run, profile_.scenario_runs.back(),
                                     scenario_record_, profile_, flow, mouse, now);
                toasts_.render(canvas_, th, now);
            }
            break;
        case core::Screen::Shoot:
            if (const core::Shoot* s = flow.shoot()) render_shoot(canvas_, *s, field, now);
            break;
        case core::Screen::Sensor:
            if (const core::Sensor* s = flow.sensor()) render_sensor(canvas_, *s, field, now);
            break;
        case core::Screen::Replay:
            if (const core::ReplayPlayer* r = flow.replay()) {
                render_replay(
                    canvas_, th, *r, core::run_title(profile_, r->replay().run.summary.options),
                    flow.replay_back(), effects_, trail_, fps, now, profile_.settings.textures);
                toasts_.render(canvas_, th, now, field.w);
            }
            break;
    }
}

}  // namespace aim::app
