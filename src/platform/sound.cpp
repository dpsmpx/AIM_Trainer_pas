#include "platform/sound.h"

#include <utility>
#include <vector>

namespace aim::platform {

namespace {

constexpr int kSampleRate = 48'000;
constexpr float kVolume = 0.25F;

}  // namespace

Sound::Sound() {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        problem_ = SDL_GetError();
        return;
    }
    subsystem_ = true;
    // Стерео: шаги признака 3D — со стороны (D-86); тоны — в оба канала.
    const SDL_AudioSpec spec{.format = SDL_AUDIO_F32, .channels = 2, .freq = kSampleRate};
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (stream_ == nullptr) {
        problem_ = SDL_GetError();
        return;
    }
    // Забор данных потоком устройства — для момента выхода тона сигнала.
    SDL_SetAudioStreamGetCallback(stream_, on_get, this);
    SDL_ResumeAudioStreamDevice(stream_);
}

void SDLCALL Sound::on_get(void* self, SDL_AudioStream* /*stream*/, int additional, int total) {
    // Нужно меньше, чем просят, — в потоке есть данные: тон сигнала,
    // поданный после очистки, начинает этот забор (§10).
    auto* sound = static_cast<Sound*>(self);
    if (!sound->pending_ || additional >= total) return;
    sound->pending_ = false;
    sound->output_ = Output{.put_at = sound->signal_put_, .out_at = SDL_GetTicksNS()};
}

Sound::~Sound() {
    if (stream_ != nullptr) SDL_DestroyAudioStream(stream_);
    if (subsystem_) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}

void Sound::beep(core::Beep beep) {
    if (stream_ == nullptr) return;
    play(core::stereo(core::tone(beep, kSampleRate, kVolume)));
}

void Sound::steps(double pan) {
    if (stream_ == nullptr) return;
    play(core::stereo(core::footsteps(kSampleRate, kVolume), pan));
}

void Sound::play(const std::vector<float>& samples) {
    SDL_LockAudioStream(stream_);
    // Новый звук обрывает прежний: очередь не копится, тон — вовремя; тон
    // сигнала, ещё не забранный, — тоже.
    pending_ = false;
    SDL_ClearAudioStream(stream_);
    SDL_PutAudioStreamData(stream_, samples.data(),
                           static_cast<int>(samples.size() * sizeof(float)));
    SDL_UnlockAudioStream(stream_);
}

std::optional<core::Nanoseconds> Sound::signal(core::Beep beep) {
    if (stream_ == nullptr) return std::nullopt;
    const std::vector<float> samples = core::stereo(core::tone(beep, kSampleRate, kVolume));
    // Под замком: поток устройства не заберёт данные между очисткой,
    // подачей и отметкой.
    SDL_LockAudioStream(stream_);
    SDL_ClearAudioStream(stream_);
    const core::Nanoseconds put = SDL_GetTicksNS();
    SDL_PutAudioStreamData(stream_, samples.data(),
                           static_cast<int>(samples.size() * sizeof(float)));
    pending_ = true;
    signal_put_ = put;
    output_.reset();
    SDL_UnlockAudioStream(stream_);
    return put;
}

std::optional<Sound::Output> Sound::take_output() {
    if (stream_ == nullptr) return std::nullopt;
    SDL_LockAudioStream(stream_);
    std::optional<Output> out = std::exchange(output_, std::nullopt);
    SDL_UnlockAudioStream(stream_);
    return out;
}

int Sound::queued_bytes() const {
    return stream_ != nullptr ? SDL_GetAudioStreamQueued(stream_) : 0;
}

}  // namespace aim::platform
