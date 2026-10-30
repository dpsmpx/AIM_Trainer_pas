#pragma once

// Нейросеть в редакторе сценария (D-98): вид «Нейросеть» на месте строк
// опций — запрос игрока, «Отправить», ответ модели и план правок,
// «Применить» и «Отбросить», «Вернуть прежний»; рядом — настройки
// нейросети: поставщик, модель, адрес своего, ключ, «Запросов в день»,
// расход, проверка подключения, путь к ffmpeg. «По видео…» (D-99) — запись
// игры к запросу: файл, отрезок, игра; кадры отрезка уходят с запросом.
// Без сети, окна и процессов: запросы к модели, ключ, запись настроек,
// диалог файла и ffmpeg — программе (запросы ниже), итог — обратно.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "core/ai_agent.h"
#include "core/flow.h"
#include "core/layout.h"
#include "core/scenario_ops.h"
#include "core/video.h"

namespace aim::core {

/// Запрос игрока — не длиннее, знаков.
inline constexpr int kMaxAiRequestChars = 1000;

/// Игра записи — не длиннее, знаков; шаг «−»/«+» начала отрезка, с.
inline constexpr int kMaxGameChars = 60;
inline constexpr double kClipStepS = 0.5;

/// Запись к «Отправить» (D-99): кадры отрезка clip файла path готовит
/// программа ffmpeg игрока; уходят кадры и игра, файл — нет.
struct AiVideoSend {
    std::string ffmpeg;
    std::string path;
    Clip clip;
    std::string game;
};
/// «Отправить»: разговор о сценарии draft по запросу request (D-98).
struct AiSend {
    ProviderSettings settings;
    ScenarioDraft draft;
    std::string request;
    int requests_per_day = kDefaultAiRequestsPerDay;
    std::optional<AiVideoSend> video;
};
/// «Прервать» — или редактор закрыт посреди разговора.
struct AiCancel {};
/// «Проверить подключение»: одно обращение к модели.
struct AiCheck {
    ProviderSettings settings;
    ScenarioDraft draft;
    int requests_per_day = kDefaultAiRequestsPerDay;
};
/// Ключ поставщика — в хранилище; пустой — забыть.
struct AiSaveKey {
    Provider provider = Provider::Anthropic;
    std::string key;
};
/// Настройки нейросети изменились — записать (aim_trainer.ini).
struct SaveAi {
    AiSettings settings;
};
/// «Выбрать…» записи: системный диалог файла с папки start (пусто — папка
/// видео системы).
struct VideoPick {
    std::string start;
};
/// Прочитать запись path: длительность (video_read).
struct VideoProbe {
    std::string ffmpeg;
    std::string path;
};
/// Кадр записи path в момент at_s — для шкалы (video_thumb).
struct VideoThumb {
    std::string ffmpeg;
    std::string path;
    double at_s = 0.0;
};
/// Проверить ffmpeg (ffmpeg_checked).
struct FfmpegCheck {
    std::string ffmpeg;
};

/// Итог разговора — от программы.
struct AiOutcome {
    bool ok = false;  ///< модель ответила; нет — error
    std::string reply;
    std::vector<std::string> plan;
    std::vector<std::string> notes;
    std::string error;
    ScenarioDraft result;  ///< сценарий после правок
    bool changed = false;  ///< result отличается от отправленного
};

/// Ключ поставщика: задан ли и его последние знаки; хранилище — системное
/// или нет и почему.
struct AiKeyState {
    bool has_key = false;
    std::string tail;
    bool persistent = false;
    std::string why;
};

/// Запись «По видео…» (D-99): файл, его длительность, отрезок и игра.
struct AiVideo {
    std::string path;         ///< файл — только на этом компьютере
    double duration_s = 0.0;  ///< 0 — не прочитана
    Clip clip;
    std::string game;
    bool reading = false;  ///< ffmpeg читает запись
    std::string problem;   ///< запись или кадр не получены — почему
    std::string thumb;     ///< кадр шкалы — BMP; пусто — нет
    std::uint64_t thumb_id = 0;  ///< новый кадр — новый номер (текстура окна)
    bool attached = false;  ///< кадры уйдут с запросом
};

/// Поле вида, куда идёт набранный текст.
enum class AiField : std::uint8_t { None, Request, Model, Url, Key, Game, Ffmpeg };
/// Разговор: нет, ждём модель, ответ готов, прерван ошибкой.
enum class AiState : std::uint8_t { Idle, Waiting, Done, Failed };

class AiPanel {
public:
    using Request = std::variant<AiSend, AiCancel, AiCheck, AiSaveKey, SaveAi, VideoPick,
                                 VideoProbe, VideoThumb, FfmpegCheck>;

    // ---- От программы ----
    void set_settings(AiSettings settings) { settings_ = std::move(settings); }
    void set_key_state(AiKeyState state) { key_ = std::move(state); }
    /// Расход за день и всего — от программы, по каждому обращению.
    void set_usage(const AiUsage& usage) { settings_.usage = usage; }
    /// Сколько обращений к модели сделано в разговоре.
    void progress(int calls) { calls_ = calls; }
    void finished(AiOutcome outcome);
    /// Итог проверки подключения: ok и текст игроку.
    void checked(bool ok, std::string text);
    /// Диалог файла записи ответил: прочитать её.
    void video_chosen(std::string path);
    /// Запись прочитана: длительность; 0 — нет, problem — почему.
    void video_read(double duration_s, std::string problem);
    /// Кадр шкалы готов — BMP; пусто — нет, problem — почему.
    void video_thumb(std::string bmp, std::string problem);
    /// Итог проверки ffmpeg: ok и текст игроку.
    void ffmpeg_checked(bool ok, std::string text);

    // ---- Редактор ----
    /// Редактор открыт заново: прежний разговор, план и версии — забыты;
    /// запрос — набран, как был.
    void reset();
    /// Вид «Нейросеть» открыт: текст — в поле запроса (в настройках и виде
    /// записи — никуда, пока не выбрано поле).
    void focus_request() {
        field_ = settings_open_ || video_open_ ? AiField::None : AiField::Request;
    }
    /// Набор — в имя сценария: поле вида отпущено (ключ — в хранилище).
    void release_focus();
    /// Щелчок в виде; current — сценарий редактора. «Применить» и «Вернуть
    /// прежний» — новый сценарий редактора; иначе — пусто.
    std::optional<ScenarioDraft> click(Vec2 p, const ScenarioDraft& current,
                                       const Rect& area = ai_area());
    /// Enter — «Отправить» в поле запроса, в поле настроек — записать его;
    /// Backspace — знак назад. true — клавиша взята видом.
    bool key(Key key, const ScenarioDraft& current);
    void text(std::string_view text);
    /// Редактор закрыт: ждём модель — прервать.
    void close();

    std::vector<Request> take_requests() { return std::exchange(requests_, {}); }

    // ---- Что видно ----
    [[nodiscard]] const AiSettings& settings() const { return settings_; }
    [[nodiscard]] const AiKeyState& key_state() const { return key_; }
    [[nodiscard]] bool settings_open() const { return settings_open_; }
    [[nodiscard]] AiField field() const { return field_; }
    [[nodiscard]] const std::string& request() const { return request_; }
    /// Набираемый ключ: на экране — точками.
    [[nodiscard]] const std::string& key_input() const { return key_input_; }
    [[nodiscard]] AiState state() const { return state_; }
    [[nodiscard]] int calls() const { return calls_; }
    [[nodiscard]] const AiOutcome& outcome() const { return outcome_; }
    /// Ошибка до отправки или итог «Прервать»; нет — пусто.
    [[nodiscard]] const std::string& notice() const { return notice_; }
    [[nodiscard]] std::size_t versions() const { return versions_.count(); }
    /// План можно применить: модель ответила и сценарий изменился.
    [[nodiscard]] bool can_apply() const { return state_ == AiState::Done && outcome_.changed; }
    [[nodiscard]] bool checking() const { return checking_; }
    [[nodiscard]] const std::string& check_text() const { return check_text_; }
    [[nodiscard]] bool check_ok() const { return check_ok_; }
    [[nodiscard]] bool video_open() const { return video_open_; }
    [[nodiscard]] const AiVideo& video() const { return video_; }
    /// Разговор начат с записью: пока модель не спрошена — готовятся кадры.
    [[nodiscard]] bool sent_video() const { return sent_video_; }
    [[nodiscard]] bool ffmpeg_checking() const { return ffmpeg_checking_; }
    [[nodiscard]] const std::string& ffmpeg_text() const { return ffmpeg_text_; }
    [[nodiscard]] bool ffmpeg_ok() const { return ffmpeg_ok_; }

private:
    void send(const ScenarioDraft& current);
    /// Почему отправить нельзя; можно — пусто.
    [[nodiscard]] std::string blocker() const;
    void click_settings(Vec2 p, const ScenarioDraft& current, const Rect& area);
    void click_video(Vec2 p, const Rect& area);
    /// Отрезок изменился: в границах записи, кадр шкалы — по его началу.
    void clip_changed();
    /// Проверить ffmpeg из настроек — если ещё не проверен этот путь.
    void check_ffmpeg(bool again);
    /// Поле f — в фокус: прежнее поле настроек записывается.
    void focus(AiField f);
    void save_settings() { requests_.emplace_back(SaveAi{.settings = settings_}); }
    std::string& model();

    AiSettings settings_;
    AiKeyState key_;
    std::string request_;
    std::string key_input_;
    AiOutcome outcome_;
    std::string notice_;
    ScenarioVersions versions_;
    std::string check_text_;
    AiVideo video_;
    std::string ffmpeg_text_;
    std::optional<std::string> ffmpeg_checked_for_;  ///< путь последней проверки
    std::vector<Request> requests_;
    int calls_ = 0;
    AiField field_ = AiField::None;
    AiState state_ = AiState::Idle;
    bool settings_open_ = false;
    bool checking_ = false;
    bool check_ok_ = false;
    bool video_open_ = false;
    bool sent_video_ = false;
    bool ffmpeg_checking_ = false;
    bool ffmpeg_ok_ = false;
};

}  // namespace aim::core
