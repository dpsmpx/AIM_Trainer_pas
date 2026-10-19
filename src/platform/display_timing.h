#pragma once

// Вывод кадра на экран (D-75): когда кадр, отданный на показ, на самом деле
// пошёл на монитор, и развёртка монитора — для вычета из реакции.
//
// На Windows с рендером Direct3D 11 (рендер SDL по умолчанию) — статистика
// кадров его цепочки показа в модели flip: GetLastPresentCount сразу после
// показа даёт номер кадра, GetFrameStatistics в следующих кадрах — номер
// последнего выведенного и обновление монитора, на котором он выведен, и
// время одного из обновлений по QueryPerformanceCounter — тем же часам, что
// у SDL_GetTicksNS. Строки кадра монитора (всего и видимых) и частота — из
// QueryDisplayConfig для монитора окна. Документация DXGI предупреждает:
// при нескольких мониторах и чужих полноэкранных программах статистика
// ненадёжна, на системах с аппаратной очередью кадров может не обновляться
// без DwmFlush. Тогда вывода у кадра нет — и вычета тоже (D-75: при
// сомнении — меньше). На других системах и с другим рендером — ничего.
//
// Указатель на цепочку показа берётся у рендера каждый раз: после сброса
// видеокарты SDL создаёт новую, и ожидающие кадры прежней забываются.

#include <memory>
#include <string>
#include <vector>

#include "core/latency.h"
#include "core/time.h"

struct SDL_Renderer;
struct SDL_Window;

namespace aim::platform {

class DisplayTiming {
public:
    DisplayTiming(SDL_Window* window, SDL_Renderer* renderer);
    ~DisplayTiming();
    DisplayTiming(const DisplayTiming&) = delete;
    DisplayTiming& operator=(const DisplayTiming&) = delete;
    DisplayTiming(DisplayTiming&&) = delete;
    DisplayTiming& operator=(DisplayTiming&&) = delete;

    /// Статистика кадров есть: Windows, рендер Direct3D 11.
    [[nodiscard]] bool active() const;
    /// Почему нет вывода или развёртки — для журнала; всё есть — пусто.
    [[nodiscard]] std::string problem() const;

    /// Окно перешло на другой монитор или сменился режим: строки и частота —
    /// заново.
    void update_display();

    /// Кадр отдан на показ в presented_at — сразу после SDL_RenderPresent.
    /// Строка окна в пикселях у строки поля замера y — row_offset + y ·
    /// row_scale.
    void presented(core::Nanoseconds presented_at, double row_offset, double row_scale);

    /// Кадры, вывод которых стал известен с прошлого вызова, по порядку.
    std::vector<core::FrameDisplay> poll();

    /// Развёртка монитора окна (vblank — 0); неизвестна — пустая.
    [[nodiscard]] core::Scanout scanout() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace aim::platform
