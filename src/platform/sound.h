#pragma once

// Звук через SDL3 (ROADMAP, шаг «Звук»): тон уходит в поток вывода и играет
// сам, кадр его не ждёт — у образца Console.Beep останавливал программу на
// всё время звука и завышал реакцию (AUD-06). Нет устройства вывода —
// программа работает молча. Поток — стерео: тоны — посередине, шаги
// признака 3D (D-86) — со своей стороны. Тон сигнала замера на звук
// (D-85) — с моментом подачи и моментом, когда его забрал поток
// устройства: раньше этого к динамику он не уходит (docs/ARCHITECTURE.md,
// §10).

#include <SDL3/SDL.h>

#include <optional>
#include <string>
#include <vector>

#include "core/time.h"
#include "core/tone.h"

namespace aim::platform {

class Sound {
public:
    Sound();
    ~Sound();
    Sound(const Sound&) = delete;
    Sound& operator=(const Sound&) = delete;

    [[nodiscard]] bool active() const { return stream_ != nullptr; }
    [[nodiscard]] const std::string& problem() const { return problem_; }

    /// Сыграть тон сразу, оборвав прежний, — без ожидания.
    void beep(core::Beep beep);
    /// Шаги противника перед выходом (D-86) со стороны pan (−1 слева … +1
    /// справа), как beep.
    void steps(double pan);

    /// Сыграть тон сигнала замера на звук (D-85), как beep: момент подачи
    /// в поток — по часам SDL_GetTicksNS; нет устройства — пусто.
    [[nodiscard]] std::optional<core::Nanoseconds> signal(core::Beep beep);
    /// Тон сигнала, поданный в put_at, забран потоком устройства в out_at:
    /// к динамику он уходит не раньше. Ещё не забран — пусто; отдаётся
    /// один раз. Новый beep до забора тон отменяет — вычета не будет.
    struct Output {
        core::Nanoseconds put_at = 0;
        core::Nanoseconds out_at = 0;
    };
    [[nodiscard]] std::optional<Output> take_output();
    /// Байт в очереди потока — для проверки.
    [[nodiscard]] int queued_bytes() const;

private:
    /// Сыграть отсчёты стерео сразу, оборвав прежнее.
    void play(const std::vector<float>& samples);
    /// Поток устройства забирает данные — под замком потока.
    static void SDLCALL on_get(void* self, SDL_AudioStream* stream, int additional, int total);

    SDL_AudioStream* stream_ = nullptr;
    std::string problem_;
    bool subsystem_ = false;
    // Под замком потока (SDL_LockAudioStream): тон сигнала ждёт забора,
    // когда подан и когда забран.
    bool pending_ = false;
    core::Nanoseconds signal_put_ = 0;
    std::optional<Output> output_;
};

}  // namespace aim::platform
