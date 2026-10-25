#pragma once

// Экраны программы: что показать и что сделать по событиям переходов
// (core/flow.h) и меню (core/menu.h) — эффекты, след курсора, звук,
// уведомления, запись профиля и истории замеров (app/player_files.h), смена
// профиля и папки сохранений. Рисуют app/menu_view.h и app/game_view.h на
// холсте app/canvas.h.

#include <SDL3/SDL.h>

#include <cstddef>
#include <optional>
#include <string>

#include "app/ai_session.h"
#include "app/canvas.h"
#include "app/effects.h"
#include "app/menu_view.h"
#include "app/player_files.h"
#include "app/text.h"
#include "app/toast.h"
#include "app/video_session.h"
#include "core/flow.h"
#include "core/menu.h"
#include "core/profile.h"
#include "core/random.h"
#include "core/tone.h"
#include "platform/folders.h"
#include "platform/key_store.h"
#include "platform/sound.h"

namespace aim::app {

class Screens {
public:
    Screens(SDL_Window* window, SDL_Renderer* renderer, Text& text, core::Profile& profile,
            PlayerFiles& files, core::Random& rng, core::Menu& menu, platform::Sound& sound);

    /// Программа запущена в момент now: меню появляется.
    void start(core::Nanoseconds now);
    /// Уведомление вверху окна.
    void message(std::string text) { toasts_.push(std::move(text)); }
    /// Игрок подтвердил выход в меню (D-62): программа закрывается.
    [[nodiscard]] bool quit_requested() const { return quit_requested_; }

    /// До ввода кадра: в меню набор под курсором — выбранный, ползунок
    /// справки — за курсором, пока ЛКМ зажата (left_held).
    void before_input(const core::Flow& flow, core::Vec2 mouse, bool left_held,
                      core::Nanoseconds now);
    /// После Flow::update: события переходов и меню — эффекты, файлы,
    /// уведомления; след курсора и частицы.
    void after_update(core::Flow& flow, core::Vec2 mouse, core::Nanoseconds now);
    /// Нарисовать текущий экран на момент now.
    void render(const core::Flow& flow, core::Vec2 mouse, int fps, core::Nanoseconds now);
    /// Программа закрывается: отложенная запись профиля — сейчас.
    void shutdown();
    /// Замер здоровья окончен (D-88): сессия — в файл здоровья и профиль.
    void health_finished(core::HealthSession session);
    /// Проверка текста (--text-check, D-43): не поместившиеся надписи — в
    /// журнал.
    void check_text(bool on) { canvas_.check_text(on); }
    [[nodiscard]] std::size_t clipped_texts() const { return canvas_.clipped_texts(); }
    [[nodiscard]] std::size_t untranslated_texts() const { return canvas_.untranslated_texts(); }
    /// Устройство рендера сброшено (§10): картинки холста — заново.
    void forget_textures() { canvas_.forget_textures(); }
    /// Разговор с нейросетью (D-98): проверки подменяют им сеть.
    AiSession& ai_session() { return ai_session_; }
    /// ffmpeg записи (D-99): проверки подменяют его.
    VideoSession& video_session() { return video_session_; }

private:
    /// Записать профиль; посреди замера — по его концу (AUD-40): запись в
    /// кадре замера отнимала бы время у кадра.
    void save();
    /// Смена экрана: меню заново, эффекты замера с нуля, звук конца.
    void screen_changed(const core::ScreenChanged& s, core::Nanoseconds now);
    /// Событие замера: эффекты и звук.
    void game_event(const core::GameEvent& g, core::Stimulus stimulus, core::Field field,
                    const core::Theme& th, bool replay, core::Nanoseconds now);
    /// Замер записан в профиль: строка истории, реплей рекорда, профиль.
    void run_finished(const core::RunFinished& run);
    /// Составной сценарий окончен (D-97): итог — в профиль и файл итогов,
    /// новый ли рекорд сценария — экрану итога.
    void scenario_finished(const core::ScenarioFinished& done);
    /// Запрос меню: файлы, папка, тема, реплей.
    void menu_request(const core::MenuRequest& r, core::Flow& flow, core::Nanoseconds now);
    /// Редактор темы (D-51) — темой из настроек: встроенная запишется новой
    /// темой игрока «Своя N», тема игрока — своим файлом.
    void edit_theme();
    /// Тема из редактора — в файл темы игрока; она — тема профиля.
    void save_theme(const core::SaveTheme& t);
    /// Ответ диалога выбора папки сохранений (D-33): перейти на неё.
    void take_folder_choice();
    /// Ответ диалога импорта сценария (D-97): прочитать файл — в список.
    void take_import_choice();
    /// Ответ диалога записи игры (D-99): прочитать её в панели нейросети.
    void take_video_choice();
    /// Звук, если он включён в настройках.
    void play(core::Beep beep);
    /// Тема из настроек (D-44): встроенная или файл игрока; перечитывается,
    /// когда меняется имя темы или папка сохранений.
    const core::Theme& theme();

    SDL_Window* window_;
    Text& text_;
    Canvas canvas_;
    core::Profile& profile_;
    PlayerFiles& files_;
    core::Random& rng_;
    core::Menu& menu_;
    platform::Sound& sound_;
    MenuView menu_view_;
    Effects effects_;
    CursorTrail trail_;
    Toasts toasts_;
    platform::FolderPicker folder_picker_;
    platform::FolderPicker import_picker_;  ///< файл сценария для импорта (D-97)
    platform::FolderPicker video_picker_;  ///< запись игры для нейросети (D-99)
    platform::KeyStore keys_;              ///< ключи нейросети (D-98)
    VideoSession video_session_;           ///< ffmpeg записи (D-99)
    AiSession ai_session_{files_, keys_, video_session_};
    /// Ключ какого поставщика показан в панели нейросети; не спрашивался — пусто.
    std::optional<core::Provider> ai_key_for_;
    bool quit_requested_ = false;  ///< подтверждён выход (D-62)
    bool in_run_ = false;          ///< идёт замер: профиль не пишется
    bool save_pending_ = false;    ///< профиль ждёт конца замера
    bool scenario_record_ = false;  ///< итог сценария — его новый рекорд (D-97)
    core::Theme theme_ = core::kThemes.front().theme;
    std::string theme_for_;  ///< папка и имя темы, по которым прочитана theme_
};

}  // namespace aim::app
