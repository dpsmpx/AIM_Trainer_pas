#include "core/ai_panel.h"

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

void AiPanel::reset() {
    close();
    settings_open_ = false;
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
    if (clean_name(request_).empty()) {
        notice_ = tr("Напишите, что сделать со сценарием");
        return;
    }
    requests_.emplace_back(AiSend{.settings = provider_settings(settings_),
                                  .draft = current,
                                  .request = request_,
                                  .requests_per_day = settings_.requests_per_day});
    state_ = AiState::Waiting;
    calls_ = 0;
    outcome_ = {};
    notice_.clear();
}

std::optional<ScenarioDraft> AiPanel::click(Vec2 p, const ScenarioDraft& current) {
    if (settings_open_) {
        click_settings(p, current);
        return std::nullopt;
    }
    if (ai_settings_open().contains(p)) {
        focus(AiField::None);
        settings_open_ = true;
        return std::nullopt;
    }
    if (ai_request_box().contains(p)) {
        focus(AiField::Request);
        return std::nullopt;
    }
    if (ai_send().contains(p)) {
        if (state_ == AiState::Waiting) {
            requests_.emplace_back(AiCancel{});
            state_ = AiState::Idle;
            notice_ = tr("Запрос прерван");
        } else {
            send(current);
        }
        return std::nullopt;
    }
    if (can_apply() && ai_apply().contains(p)) {
        // Прежний сценарий редактора — в версии: «Вернуть прежний».
        versions_.push(current);
        ScenarioDraft result = std::move(outcome_.result);
        state_ = AiState::Idle;
        outcome_ = {};
        notice_ = tr("План применён: «Сохранить» — записать сценарий");
        return result;
    }
    if ((state_ == AiState::Done || state_ == AiState::Failed) && ai_discard().contains(p)) {
        state_ = AiState::Idle;
        outcome_ = {};
        notice_.clear();
        return std::nullopt;
    }
    if (versions_.count() > 0 && ai_revert().contains(p)) {
        notice_ = tr("Вернулся сценарий до правки нейросети");
        return versions_.undo();
    }
    return std::nullopt;
}

void AiPanel::click_settings(Vec2 p, const ScenarioDraft& current) {
    if (ai_settings_close().contains(p)) {
        focus(AiField::Request);
        settings_open_ = false;
        return;
    }
    if (ai_setting_row(AiSettingRow::Provider).contains(p)) {
        focus(AiField::None);
        settings_.provider =
            static_cast<Provider>((static_cast<int>(settings_.provider) + 1) % kProviderCount);
        key_input_.clear();
        check_text_.clear();
        save_settings();
        return;
    }
    if (ai_setting_row(AiSettingRow::Model).contains(p)) {
        focus(AiField::Model);
        return;
    }
    if (settings_.provider == Provider::Custom && ai_setting_row(AiSettingRow::Url).contains(p)) {
        focus(AiField::Url);
        return;
    }
    if (ai_key_clear().contains(p)) {
        key_input_.clear();
        focus(AiField::None);
        requests_.emplace_back(AiSaveKey{.provider = settings_.provider, .key = {}});
        return;
    }
    if (ai_setting_row(AiSettingRow::Key).contains(p)) {
        focus(AiField::Key);
        return;
    }
    const auto step = [&](int delta) {
        focus(AiField::None);
        step_ai_limit(settings_, delta);
        save_settings();
    };
    if (ai_limit_minus().contains(p)) {
        step(-1);
        return;
    }
    if (ai_limit_plus().contains(p)) {
        step(1);
        return;
    }
    if (ai_check().contains(p)) {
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
        case Key::PageDown: return false;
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
    }
}

}  // namespace aim::core
