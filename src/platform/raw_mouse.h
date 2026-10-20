#pragma once

// Свой поток сырого ввода мыши (D-24): время нажатия для замера реакции.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/click_time.h"

namespace aim::platform {

/// Поток сырого ввода мыши.
///
/// На Windows — отдельный поток с невидимым окном сообщений: мышь
/// зарегистрирована RegisterRawInputDevices без флагов (ввод приходит, пока
/// программа впереди), приоритет потока — THREAD_PRIORITY_TIME_CRITICAL, и на
/// каждое WM_INPUT с нажатием поток сразу ставит метку SDL_GetTicksNS. Он же
/// копит движение мыши в отсчётах — взгляд 3D-замера (D-58). На других
/// системах потока нет: active() — false, нажатий и движения нет, а время
/// клика — из события SDL.
///
/// Сырой ввод мыши в процессе получает один приёмник, поэтому приёмник — один
/// на процесс: второй экземпляр, пока жив первый, не запускается. По той же
/// причине, пока поток работает, программа не включает режим relative SDL:
/// он регистрирует сырой ввод мыши на себя, а выключаясь — снимает
/// регистрацию вовсе (D-24); взгляд 3D-замера тогда — из этого потока (D-58).
///
/// Создаётся после SDL_Init: метки — часы SDL.
class RawMouse {
public:
    RawMouse();
    ~RawMouse();
    RawMouse(const RawMouse&) = delete;
    RawMouse& operator=(const RawMouse&) = delete;
    RawMouse(RawMouse&&) = delete;
    RawMouse& operator=(RawMouse&&) = delete;

    /// Поток работает и мышь зарегистрирована; поток остановился — false, и
    /// время клика — из события SDL (AUD-51).
    [[nodiscard]] bool active() const;

    /// Почему потока нет или почему он остановился — для журнала и заголовка
    /// окна; при работе — пусто.
    [[nodiscard]] std::string problem() const;

    /// Остановить поток: дальше active() — false. Деструктор делает то же;
    /// второй вызов ничего не делает.
    void stop();

    /// Дописать в out нажатия, пришедшие с прошлого вызова, по порядку времени.
    void drain(std::vector<core::RawPress>& out);

    /// Движение мыши с запуска потока, отсчёты сырого ввода (lLastX, lLastY):
    /// без ускорения указателя Windows.
    [[nodiscard]] core::RawMotion motion() const;

    /// Период опроса мыши (D-75): по промежуткам между отчётами движения
    /// одной мыши (core::polling_period); мало отчётов или потока нет —
    /// пусто.
    [[nodiscard]] std::optional<core::Nanoseconds> polling_period() const;

    /// Калибровка второй мышью (D-89): копить отчёты всех мышей — время,
    /// устройство (hDevice), движение, нажатие — для drain_reports; выключено
    /// — не копятся, накопленные забываются. Без потока — ничего.
    void watch(bool on);
    /// Дописать в out отчёты с прошлого вызова, по порядку времени.
    void drain_reports(std::vector<core::RawReport>& out);

    /// Ждать нажатия не дольше timeout, нс: true — есть нажатия для drain.
    /// Поток будит ожидание сразу, как поставил метку. Без потока — сразу false.
    bool wait_for_press(core::Nanoseconds timeout);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace aim::platform
