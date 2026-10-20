// Свой поток сырого ввода мыши на Windows (D-24). Устроен так же, как поток
// сырого ввода SDL3 (src/video/windows/SDL_windowsrawinput.c): окно только для
// сообщений, мышь без флагов регистрации, приоритет TIME_CRITICAL, ожидание
// MsgWaitForMultipleObjectsEx до ввода или сигнала остановки.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <SDL3/SDL_timer.h>
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "core/latency.h"
#include "platform/raw_mouse.h"

namespace aim::platform {

namespace {

using core::MouseButton;

constexpr wchar_t kWindowClass[] = L"AimTrainerRawMouse";

// Сколько нажатий ждут drain; главный цикл забирает их каждый кадр, так что
// предел нужен, только если цикл стоит.
constexpr std::size_t kMaxQueued = 256;

// Промежутков между отчётами движения для периода опроса (D-75): последние.
constexpr std::size_t kPollingGaps = 1024;

// Отчётов мышей ждут drain_reports при калибровке второй мышью (D-89):
// главный цикл забирает их каждый кадр, предел — если цикл стоит.
constexpr std::size_t kMaxReports = 8192;

// Сырой ввод мыши в процессе получает один приёмник (RegisterRawInputDevices
// для одного вида устройств — одна запись на процесс).
std::atomic<bool> g_receiver_taken{false};

// Нажатия, которые Windows делает из касаний экрана и пера, помечены подписью
// в ulExtraInformation (MI_WP_SIGNATURE); SDL такие сырые события тоже
// отбрасывает (GetMouseMessageSource в SDL_windowsevents.c).
constexpr ULONG kPenOrTouchMask = 0xFFFFFF00;
constexpr ULONG kPenOrTouchSignature = 0xFF515700;

std::string win32_error(const char* call) {
    // Журнал — не переводится.
    return std::string(call) + ": ошибка Windows " + std::to_string(GetLastError());
}

}  // namespace

struct RawMouse::Impl {
    std::thread thread;
    HANDLE stop_event = nullptr;
    bool owns_receiver = false;

    std::mutex mutex;
    std::condition_variable started_cv;
    bool started = false;  // под mutex
    std::atomic<bool> active{false};
    std::string problem;                // под mutex
    std::vector<core::RawPress> queue;  // под mutex
    core::RawMotion motion;             // под mutex: движение с запуска (D-58)
    // Под mutex: промежутки между отчётами движения одной мыши — кольцом, и
    // последний отчёт (D-75).
    std::array<core::Nanoseconds, kPollingGaps> gaps{};
    std::size_t gap_count = 0;
    std::size_t gap_next = 0;
    HANDLE last_device = nullptr;
    core::Nanoseconds last_motion = 0;
    std::condition_variable pressed_cv;  // в queue новые нажатия
    // Калибровка второй мышью (D-89): копить ли отчёты всех мышей, и они —
    // под mutex.
    std::atomic<bool> watching{false};
    std::vector<core::RawReport> reports;

    void run();
    void handle(HRAWINPUT input, core::Nanoseconds time);
    void finish_start(bool ok, std::string why);
    /// Поток выходит: active — false, why — почему (AUD-51).
    void finish_run(std::string why);
};

void RawMouse::Impl::finish_start(bool ok, std::string why) {
    const std::lock_guard lock(mutex);
    active = ok;
    problem = std::move(why);
    started = true;
    started_cv.notify_one();
}

void RawMouse::Impl::finish_run(std::string why) {
    {
        const std::lock_guard lock(mutex);
        active = false;
        problem = std::move(why);
    }
    // Кто ждёт нажатия — дальше без потока.
    pressed_cv.notify_all();
}

void RawMouse::Impl::run() {
    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = DefWindowProcW;  // DefWindowProcW освобождает данные WM_INPUT
    wc.hInstance = instance;
    wc.lpszClassName = kWindowClass;
    if (RegisterClassExW(&wc) == 0) {
        finish_start(false, win32_error("RegisterClassExW"));
        return;
    }
    HWND window = CreateWindowExW(0, kWindowClass, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                  instance, nullptr);
    if (window == nullptr) {
        finish_start(false, win32_error("CreateWindowExW"));
        UnregisterClassW(kWindowClass, instance);
        return;
    }
    RAWINPUTDEVICE device{};
    device.usUsagePage = 0x01;  // Generic Desktop
    device.usUsage = 0x02;      // мышь
    device.dwFlags = 0;  // ввод — только пока программа впереди
    device.hwndTarget = window;
    if (RegisterRawInputDevices(&device, 1, sizeof device) == FALSE) {
        finish_start(false, win32_error("RegisterRawInputDevices"));
        DestroyWindow(window);
        UnregisterClassW(kWindowClass, instance);
        return;
    }
    // Метка ставится, как только поток получил WM_INPUT: поток не должен
    // ждать, пока система отдаёт процессор другим.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    finish_start(true, {});

    std::string why = "поток сырого ввода остановлен";  // не переводится
    for (;;) {
        // MWMO_INPUTAVAILABLE — проснуться и на ввод, который уже лежит в
        // очереди, а не только на новый.
        const DWORD woke =
            MsgWaitForMultipleObjectsEx(1, &stop_event, INFINITE, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (woke == WAIT_OBJECT_0) break;  // сигнал остановки
        if (woke != WAIT_OBJECT_0 + 1) {
            // Не переводится.
            why = "поток сырого ввода остановился — " + win32_error("MsgWaitForMultipleObjectsEx");
            break;
        }
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE) != FALSE) {
            if (msg.message == WM_INPUT) {
                handle(reinterpret_cast<HRAWINPUT>(msg.lParam), SDL_GetTicksNS());
            }
            DispatchMessageW(&msg);
        }
    }

    finish_run(std::move(why));
    device.dwFlags = RIDEV_REMOVE;
    device.hwndTarget = nullptr;
    RegisterRawInputDevices(&device, 1, sizeof device);
    DestroyWindow(window);
    UnregisterClassW(kWindowClass, instance);
}

void RawMouse::Impl::handle(HRAWINPUT input, core::Nanoseconds time) {
    RAWINPUT data{};
    UINT size = sizeof data;
    if (GetRawInputData(input, RID_INPUT, &data, &size, sizeof(RAWINPUTHEADER)) ==
        static_cast<UINT>(-1)) {
        return;
    }
    if (data.header.dwType != RIM_TYPEMOUSE) return;
    const RAWMOUSE& mouse = data.data.mouse;
    if ((mouse.ulExtraInformation & kPenOrTouchMask) == kPenOrTouchSignature) return;
    const USHORT flags = mouse.usButtonFlags;
    constexpr USHORT kAnyDown = RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN |
                                RI_MOUSE_MIDDLE_BUTTON_DOWN | RI_MOUSE_BUTTON_4_DOWN |
                                RI_MOUSE_BUTTON_5_DOWN;
    const bool pressed = (flags & kAnyDown) != 0;
    // Движение — только относительное (мышь); абсолютное (планшет, удалённый
    // рабочий стол) взгляд не поворачивает. В пакете движение — раньше
    // нажатия, как у SDL (WIN_HandleRawMouseInput).
    const bool moved =
        (mouse.usFlags & MOUSE_MOVE_ABSOLUTE) == 0 && (mouse.lLastX != 0 || mouse.lLastY != 0);
    if (!pressed && !moved) return;

    // Кнопки настоящей мыши в сыром вводе — физические. Для левши Windows
    // переставляет их уже в сообщениях окна, и SDL отдаёт логические; здесь
    // перестановка — как у SDL (WIN_SwapButtons): у события без устройства
    // (сенсорная панель, SendInput) кнопки уже переставлены.
    const bool swap = data.header.hDevice != nullptr && GetSystemMetrics(SM_SWAPBUTTON) != 0;
    {
        const std::lock_guard lock(mutex);
        // Вторая мышь (D-89): отчёт любой мыши — с её устройством.
        if (watching && reports.size() < kMaxReports)
            reports.push_back({.time = time,
                               .device = reinterpret_cast<std::uintptr_t>(data.header.hDevice),
                               .dx = moved ? static_cast<int>(mouse.lLastX) : 0,
                               .dy = moved ? static_cast<int>(mouse.lLastY) : 0,
                               .pressed = pressed});
        if (moved) {
            motion.x += mouse.lLastX;
            motion.y += mouse.lLastY;
            // Отчёты одной мыши идут по её опросу; другая мышь или сенсорная
            // панель — свой ряд.
            if (data.header.hDevice == last_device && last_motion != 0 && time > last_motion) {
                gaps.at(gap_next) = time - last_motion;
                gap_next = (gap_next + 1) % kPollingGaps;
                gap_count = std::min(gap_count + 1, kPollingGaps);
            }
            last_device = data.header.hDevice;
            last_motion = time;
        }
        if (!pressed) return;
        const auto push = [&](MouseButton button) {
            if (queue.size() >= kMaxQueued) queue.erase(queue.begin());
            queue.push_back({time, button, motion});
        };
        if ((flags & RI_MOUSE_LEFT_BUTTON_DOWN) != 0)
            push(swap ? MouseButton::Right : MouseButton::Left);
        if ((flags & RI_MOUSE_RIGHT_BUTTON_DOWN) != 0)
            push(swap ? MouseButton::Left : MouseButton::Right);
        if ((flags & RI_MOUSE_MIDDLE_BUTTON_DOWN) != 0) push(MouseButton::Middle);
        if ((flags & RI_MOUSE_BUTTON_4_DOWN) != 0) push(MouseButton::X1);
        if ((flags & RI_MOUSE_BUTTON_5_DOWN) != 0) push(MouseButton::X2);
    }
    pressed_cv.notify_one();
}

RawMouse::RawMouse() : impl_(std::make_unique<Impl>()) {
    if (g_receiver_taken.exchange(true)) {
        // Не переводится.
        impl_->problem = "сырой ввод мыши уже получает другой приёмник в этой программе";
        return;
    }
    impl_->owns_receiver = true;
    impl_->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (impl_->stop_event == nullptr) {
        impl_->problem = win32_error("CreateEventW");
        return;
    }
    // Часы SDL заводятся до потока: метки потока и событий SDL — одна шкала.
    static_cast<void>(SDL_GetTicksNS());
    try {
        impl_->thread = std::thread([impl = impl_.get()] { impl->run(); });
    } catch (const std::system_error& e) {
        // Не переводится.
        impl_->problem = std::string("поток сырого ввода не запущен: ") + e.what();
        return;
    }
    std::unique_lock lock(impl_->mutex);
    impl_->started_cv.wait(lock, [this] { return impl_->started; });
}

void RawMouse::stop() {
    if (!impl_->thread.joinable()) return;
    SetEvent(impl_->stop_event);
    impl_->thread.join();
}

RawMouse::~RawMouse() {
    stop();
    if (impl_->stop_event != nullptr) CloseHandle(impl_->stop_event);
    if (impl_->owns_receiver) g_receiver_taken = false;
}

bool RawMouse::active() const {
    return impl_->active;
}

std::string RawMouse::problem() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->problem;
}

void RawMouse::drain(std::vector<core::RawPress>& out) {
    const std::lock_guard lock(impl_->mutex);
    out.insert(out.end(), impl_->queue.begin(), impl_->queue.end());
    impl_->queue.clear();
}

std::optional<core::Nanoseconds> RawMouse::polling_period() const {
    std::vector<core::Nanoseconds> gaps;
    {
        const std::lock_guard lock(impl_->mutex);
        gaps.assign(impl_->gaps.begin(),
                    impl_->gaps.begin() + static_cast<std::ptrdiff_t>(impl_->gap_count));
    }
    return core::polling_period(gaps);
}

core::RawMotion RawMouse::motion() const {
    const std::lock_guard lock(impl_->mutex);
    return impl_->motion;
}

void RawMouse::watch(bool on) {
    const std::lock_guard lock(impl_->mutex);
    impl_->watching = on;
    if (!on) impl_->reports.clear();
}

void RawMouse::drain_reports(std::vector<core::RawReport>& out) {
    const std::lock_guard lock(impl_->mutex);
    out.insert(out.end(), impl_->reports.begin(), impl_->reports.end());
    impl_->reports.clear();
}

bool RawMouse::wait_for_press(core::Nanoseconds timeout) {
    if (!impl_->active) return false;
    std::unique_lock lock(impl_->mutex);
    return impl_->pressed_cv.wait_for(
        lock, std::chrono::nanoseconds(static_cast<std::chrono::nanoseconds::rep>(timeout)),
        [this] { return !impl_->queue.empty(); });
}

}  // namespace aim::platform
