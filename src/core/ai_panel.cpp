#include "core/ai_panel.h"

#include <algorithm>
#include <utility>

#include "core/lang.h"
#include "core/scenarios.h"

namespace aim::core {

namespace {

// Видимые знаки ASCII без пробелов — модель, адрес, ключ: вставка из буфера
// с переводом строки или пробелом на краю не портит поле.
std::string append_ascii(std::string_view field, std::string_view text, std::size_t max) {
    std::string out(field);
    for (const char c : text) {
        if (c <= ' ' || c >= '\x7f') continue;
        if (out.size() >= max) break;
        out += c;
    }
    return out;
}

void drop_last(std::string& s) {
    s = drop_last_char(s);
}

// Папка файла path: до последнего разделителя; без него — пусто.
std::string folder_of(std::string_view path) {
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string_view::npos ? std::string{} : std::string(path.substr(0, slash + 1));
}

}  // namespace

void AiPanel::finished(AiOutcome outcome) {
    if (state_ != AiState::Waiting) return;
    state_ = outcome.ok ? AiState::Done : AiState::Failed;
    outcome_ = std::move(outcome);
}

void AiPanel::checked(bool ok, std::string text) {
    checking_ = false;
    check_ok_ = ok;
    check_text_ = std::move(text);
}

void AiPanel::video_chosen(std::string path) {
    video_.path = std::move(path);
    video_.duration_s = 0.0;
    video_.clip.start_s = 0.0;
    video_.reading = true;
    video_.problem.clear();
    video_.thumb.clear();
    ++video_.thumb_id;
    video_.attached = false;
    requests_.emplace_back(VideoProbe{.ffmpeg = ffmpeg_command(settings_), .path = video_.path});
}

void AiPanel::video_read(double duration_s, std::string problem) {
    video_.reading = false;
    if (duration_s <= 0.0) {
        video_.problem = std::move(problem);
        return;
    }
    video_.duration_s = duration_s;
    video_.problem.clear();
    clip_changed();
}

void AiPanel::video_thumb(std::string bmp, std::string problem) {
    if (bmp.empty()) {
        video_.problem = std::move(problem);
        return;
    }
    video_.thumb = std::move(bmp);
    ++video_.thumb_id;
}

void AiPanel::ffmpeg_checked(bool ok, std::string text) {
    ffmpeg_checking_ = false;
    ffmpeg_ok_ = ok;
    ffmpeg_text_ = std::move(text);
}

void AiPanel::clip_changed() {
    if (video_.duration_s <= 0.0) return;
    video_.clip = clamp_clip(video_.clip, video_.duration_s);
    requests_.emplace_back(VideoThumb{
        .ffmpeg = ffmpeg_command(settings_), .path = video_.path, .at_s = video_.clip.start_s});
}

void AiPanel::check_ffmpeg(bool again) {
    const std::string ffmpeg = ffmpeg_command(settings_);
    if (ffmpeg_checking_ || (!again && ffmpeg_checked_for_ == ffmpeg)) return;
    ffmpeg_checked_for_ = ffmpeg;
    ffmpeg_checking_ = true;
    ffmpeg_text_.clear();
    requests_.emplace_back(FfmpegCheck{.ffmpeg = ffmpeg});
}

void AiPanel::reset() {
    close();
    settings_open_ = false;
    video_open_ = false;
    field_ = AiField::None;
    state_ = AiState::Idle;
    calls_ = 0;
    outcome_ = {};
    notice_.clear();
    versions_ = {};
    checking_ = false;
    check_text_.clear();
}

void AiPanel::release_focus() {
    focus(AiField::None);
}

void AiPanel::close() {
    focus(AiField::None);
    if (state_ == AiState::Waiting || checking_) requests_.emplace_back(AiCancel{});
    if (state_ == AiState::Waiting) state_ = AiState::Idle;
    checking_ = false;
}

std::string& AiPanel::model() {
    return settings_.models.at(static_cast<std::size_t>(settings_.provider));
}

void AiPanel::focus(AiField f) {
    if (field_ == f) return;
    // Поле настроек отпущено — записать его.
    if (field_ == AiField::Model || field_ == AiField::Url) save_settings();
    if (field_ == AiField::Ffmpeg) {
        settings_.ffmpeg = clean_text(settings_.ffmpeg, kMaxFfmpegPathChars);
        save_settings();
    }
    if (field_ == AiField::Key && !key_input_.empty())
        requests_.emplace_back(
            AiSaveKey{.provider = settings_.provider, .key = std::exchange(key_input_, {})});
    field_ = f;
}

std::string AiPanel::blocker() const {
    const Provider p = settings_.provider;
    if (p == Provider::Custom) {
        if (!url_allowed(settings_.url))
            return std::string(
                tr("Впишите адрес своего поставщика: https://… или http://localhost…"));
        if (settings_.models.at(static_cast<std::size_t>(p)).empty())
            return std::string(tr("Впишите модель своего поставщика"));
    } else if (!key_.has_key) {
        return std::string(tr("Нужен ключ API — «Настройки нейросети»"));
    }
    if (requests_left(settings_.usage, settings_.requests_per_day) == 0)
        return std::string(tr("Запросы к нейросети на сегодня кончились"));
    return {};
}

void AiPanel::send(const ScenarioDraft& current) {
    if (state_ == AiState::Waiting) return;
    focus(AiField::Request);
    if (std::string why = blocker(); !why.empty()) {
        notice_ = std::move(why);
        return;
    }
    // С записью можно и без слов: кадры и правила для записи — уже запрос.
    const bool video = video_.attached && video_.duration_s > 0.0;
    if (clean_name(request_).empty() && !video) {
        notice_ = tr("Напишите, что сделать со сценарием");
        return;
    }
    AiSend send{.settings = provider_settings(settings_),
                .draft = current,
                .request = request_,
                .requests_per_day = settings_.requests_per_day,
                .video = std::nullopt};
    if (video)
        send.video = AiVideoSend{.ffmpeg = ffmpeg_command(settings_),
                                 .path = video_.path,
                                 .clip = video_.clip,
                                 .game = clean_text(video_.game, kMaxGameChars)};
    requests_.emplace_back(std::move(send));
    sent_video_ = video;
    state_ = AiState::Waiting;
    calls_ = 0;
    outcome_ = {};
    notice_.clear();
}

std::optional<ScenarioDraft> AiPanel::click(Vec2 p, const ScenarioDraft& current,
                                            const Rect& area) {
    if (settings_open_) {
        click_settings(p, current, area);
        return std::nullopt;
    }
    if (video_open_) {
        click_video(p, area);
        return std::nullopt;
    }
    if (ai_settings_open(area).contains(p)) {
        focus(AiField::None);
        settings_open_ = true;
        return std::nullopt;
    }
    if (ai_video_open(area).contains(p)) {
        focus(AiField::None);
        video_open_ = true;
        // Без ffmpeg — подсказка сразу, а не после выбора файла.
        check_ffmpeg(false);
        return std::nullopt;
    }
    if (ai_request_box(area).contains(p)) {
        focus(AiField::Request);
        return std::nullopt;
    }
    if (ai_send(area).contains(p)) {
        if (state_ == AiState::Waiting) {
            requests_.emplace_back(AiCancel{});
            state_ = AiState::Idle;
            notice_ = tr("Запрос прерван");
        } else {
            send(current);
        }
        return std::nullopt;
    }
    if (can_apply() && ai_apply(area).contains(p)) {
        // Прежний сценарий редактора — в версии: «Вернуть прежний».
        versions_.push(current);
        ScenarioDraft result = std::move(outcome_.result);
        state_ = AiState::Idle;
        outcome_ = {};
        notice_ = tr("План применён: «Сохранить» — записать сценарий");
        return result;
    }
    if ((state_ == AiState::Done || state_ == AiState::Failed) && ai_discard(area).contains(p)) {
        state_ = AiState::Idle;
        outcome_ = {};
        notice_.clear();
        return std::nullopt;
    }
    if (versions_.count() > 0 && ai_revert(area).contains(p)) {
        notice_ = tr("Вернулся сценарий до правки нейросети");
        return versions_.undo();
    }
    return std::nullopt;
}

void AiPanel::click_video(Vec2 p, const Rect& area) {
    if (ai_settings_close(area).contains(p)) {
        focus(AiField::Request);
        video_open_ = false;
        return;
    }
    if (ai_video_pick(area).contains(p) || ai_video_file(area).contains(p)) {
        focus(AiField::None);
        requests_.emplace_back(VideoPick{.start = folder_of(video_.path)});
        return;
    }
    if (ai_video_game(area).contains(p)) {
        focus(AiField::Game);
        return;
    }
    focus(AiField::None);
    const bool ready = video_.duration_s > 0.0;
    if (ready && ai_apply(area).contains(p)) {
        video_.attached = true;
        video_open_ = false;
        focus(AiField::Request);
        return;
    }
    if (video_.attached && ai_discard(area).contains(p)) {
        video_.attached = false;
        return;
    }
    if (!ready) return;
    Clip& clip = video_.clip;
    if (ai_video_start_minus(area).contains(p)) {
        clip.start_s -= kClipStepS;
    } else if (ai_video_start_plus(area).contains(p)) {
        clip.start_s += kClipStepS;
    } else if (ai_video_length_minus(area).contains(p)) {
        clip.length_s -= 1.0;
    } else if (ai_video_length_plus(area).contains(p)) {
        clip.length_s += 1.0;
    } else if (const Rect bar = ai_video_timeline(area); bar.contains(p)) {
        // Щелчок по шкале — начало отрезка в этом месте записи.
        const double share =
            static_cast<double>(p.x - bar.x1) / static_cast<double>(bar.x2 - bar.x1);
        clip.start_s = std::clamp(share, 0.0, 1.0) * video_.duration_s;
    } else {
        return;
    }
    clip_changed();
}

void AiPanel::click_settings(Vec2 p, const ScenarioDraft& current, const Rect& area) {
    if (ai_settings_close(area).contains(p)) {
        focus(AiField::Request);
        settings_open_ = false;
        return;
    }
    if (ai_setting_row(AiSettingRow::Provider, area).contains(p)) {
        focus(AiField::None);
        settings_.provider =
            static_cast<Provider>((static_cast<int>(settings_.provider) + 1) % kProviderCount);
        key_input_.clear();
        check_text_.clear();
        save_settings();
        return;
    }
    if (ai_setting_row(AiSettingRow::Model, area).contains(p)) {
        focus(AiField::Model);
        return;
    }
    if (settings_.provider == Provider::Custom &&
        ai_setting_row(AiSettingRow::Url, area).contains(p)) {
        focus(AiField::Url);
        return;
    }
    if (ai_key_clear(area).contains(p)) {
        key_input_.clear();
        focus(AiField::None);
        requests_.emplace_back(AiSaveKey{.provider = settings_.provider, .key = {}});
        return;
    }
    if (ai_setting_row(AiSettingRow::Key, area).contains(p)) {
        focus(AiField::Key);
        return;
    }
    const auto step = [&](int delta) {
        focus(AiField::None);
        step_ai_limit(settings_, delta);
        save_settings();
    };
    if (ai_limit_minus(area).contains(p)) {
        step(-1);
        return;
    }
    if (ai_limit_plus(area).contains(p)) {
        step(1);
        return;
    }
    if (ai_ffmpeg_check(area).contains(p)) {
        focus(AiField::None);
        check_ffmpeg(true);
        return;
    }
    if (ai_setting_row(AiSettingRow::Ffmpeg, area).contains(p)) {
        focus(AiField::Ffmpeg);
        return;
    }
    if (ai_check(area).contains(p)) {
        focus(AiField::None);
        if (checking_ || state_ == AiState::Waiting) return;
        if (std::string why = blocker(); !why.empty()) {
            check_ok_ = false;
            check_text_ = std::move(why);
            return;
        }
        requests_.emplace_back(AiCheck{.settings = provider_settings(settings_),
                                       .draft = current,
                                       .requests_per_day = settings_.requests_per_day});
        checking_ = true;
        check_text_.clear();
    }
}

bool AiPanel::key(Key key, const ScenarioDraft& current) {
    switch (key) {
        case Key::Enter:
            if (field_ == AiField::Request) {
                send(current);
                return true;
            }
            if (field_ == AiField::None) return false;
            focus(AiField::None);
            return true;
        case Key::Backspace:
            switch (field_) {
                case AiField::None: return false;
                case AiField::Request: drop_last(request_); break;
                case AiField::Model: drop_last(model()); break;
                case AiField::Url: drop_last(settings_.url); break;
                case AiField::Key: drop_last(key_input_); break;
                case AiField::Game: drop_last(video_.game); break;
                case AiField::Ffmpeg: drop_last(settings_.ffmpeg); break;
            }
            return true;
        // Буквы и пробел — текстом (text), Esc — редактору.
        case Key::Escape:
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
        case Key::Tab:
        case Key::Shortcut: return false;
    }
    return false;
}

void AiPanel::text(std::string_view text) {
    switch (field_) {
        case AiField::None: return;
        case AiField::Request: request_ = append_text(request_, text, kMaxAiRequestChars); return;
        case AiField::Model:
            model() = append_ascii(model(), text, static_cast<std::size_t>(kMaxModelChars));
            return;
        case AiField::Url:
            settings_.url =
                append_ascii(settings_.url, text, static_cast<std::size_t>(kMaxUrlChars));
            return;
        case AiField::Key: key_input_ = append_ascii(key_input_, text, kMaxApiKeyBytes); return;
        case AiField::Game: video_.game = append_text(video_.game, text, kMaxGameChars); return;
        case AiField::Ffmpeg:
            settings_.ffmpeg = append_text(settings_.ffmpeg, text, kMaxFfmpegPathChars);
            return;
    }
}

}  // namespace aim::core
