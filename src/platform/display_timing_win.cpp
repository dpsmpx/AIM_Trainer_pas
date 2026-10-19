// Вывод кадра на экран на Windows (D-75): статистика кадров цепочки показа
// Direct3D 11 (модель flip, SDL_render_d3d11.c) и строки кадра монитора из
// QueryDisplayConfig. Документация — docs/research/REACTION_LIMITS.md, §8.2.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <SDL3/SDL_properties.h>
#include <SDL3/SDL_render.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_video.h>
#include <dxgi1_2.h>
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cwchar>
#include <deque>
#include <optional>
#include <string>
#include <vector>

#include "platform/display_timing.h"

namespace aim::platform {

namespace {

// Кадров, ждущих вывода: статистика отстаёт на несколько кадров.
constexpr std::size_t kMaxPending = 32;
// Вывод позже показа больше этого — сбой статистики, а не вывод.
constexpr core::Nanoseconds kMaxOutDelay = core::ms(100);

}  // namespace

struct DisplayTiming::Impl {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    HWND hwnd = nullptr;
    std::string problem;
    // Развёртка монитора окна (vblank — 0) и период; период известен и без
    // строк — из режима SDL.
    core::Scanout scan;
    core::Nanoseconds period = 0;
    // Монитор окна на рабочем столе: верх и высота в пикселях.
    LONG monitor_top = 0;
    LONG monitor_height = 0;

    struct Pending {
        UINT id = 0;
        core::Nanoseconds presented_at = 0;
        double row_offset = 0.0;
        double row_scale = 1.0;
    };
    std::deque<Pending> pending;
    // Последний выведенный кадр из статистики: номер и обновление.
    std::optional<UINT> last_id;
    UINT last_refresh = 0;
    IDXGISwapChain1* chain = nullptr;  // чья статистика ждётся: после сброса — другая

    [[nodiscard]] IDXGISwapChain1* swap_chain() const {
        return static_cast<IDXGISwapChain1*>(
            SDL_GetPointerProperty(SDL_GetRendererProperties(renderer),
                                   SDL_PROP_RENDERER_D3D11_SWAPCHAIN_POINTER, nullptr));
    }

    // Время QueryPerformanceCounter на часах SDL_GetTicksNS: у SDL на Windows
    // счётчик — он же (SDL_systimer.c), часы — от его начала.
    [[nodiscard]] static core::Nanoseconds ticks_of(LONGLONG qpc) {
        const auto counter = static_cast<double>(SDL_GetPerformanceCounter());
        const auto frequency = static_cast<double>(SDL_GetPerformanceFrequency());
        const auto now = static_cast<double>(SDL_GetTicksNS());
        const double at = now - (counter - static_cast<double>(qpc)) * 1e9 / frequency;
        return at > 0.0 ? static_cast<core::Nanoseconds>(at) : 0;
    }

    void read_display();
    void forget() {
        pending.clear();
        last_id.reset();
    }
};

void DisplayTiming::Impl::read_display() {
    scan = {};
    period = 0;
    problem.clear();
    // Период — из режима SDL, если строк не прочитать.
    if (const SDL_DisplayMode* mode = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
        mode != nullptr && mode->refresh_rate_numerator > 0)
        period = static_cast<core::Nanoseconds>(1e9 * mode->refresh_rate_denominator /
                                                mode->refresh_rate_numerator);
    if (hwnd == nullptr) {
        problem = "нет окна Windows — строки монитора не прочитаны";  // не переводится
        return;
    }
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &info) == 0) {
        problem = "GetMonitorInfoW — строки монитора не прочитаны";  // не переводится
        return;
    }
    monitor_top = info.rcMonitor.top;
    monitor_height = info.rcMonitor.bottom - info.rcMonitor.top;
    UINT32 path_count = 0;
    UINT32 mode_count = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &path_count, &mode_count) !=
        ERROR_SUCCESS) {
        problem = "GetDisplayConfigBufferSizes — строки монитора не прочитаны";  // не переводится
        return;
    }
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(path_count);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(mode_count);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &path_count, paths.data(), &mode_count,
                           modes.data(), nullptr) != ERROR_SUCCESS) {
        problem = "QueryDisplayConfig — строки монитора не прочитаны";  // не переводится
        return;
    }
    for (UINT32 i = 0; i < path_count; ++i) {
        const DISPLAYCONFIG_PATH_INFO& path = paths[i];
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof source;
        source.header.adapterId = path.sourceInfo.adapterId;
        source.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
            std::wcscmp(source.viewGdiDeviceName, info.szDevice) != 0)
            continue;
        const UINT32 at = path.targetInfo.modeInfoIdx;
        if (at >= mode_count || modes[at].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_TARGET) break;
        const DISPLAYCONFIG_VIDEO_SIGNAL_INFO& signal = modes[at].targetMode.targetVideoSignalInfo;
        // Повёрнутый монитор идёт строками поперёк окна, через строку — по
        // полукадрам: строки окна не известны (D-75: свет — самый ранний).
        if (path.targetInfo.rotation != DISPLAYCONFIG_ROTATION_IDENTITY ||
            signal.scanLineOrdering != DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE ||
            signal.vSyncFreq.Numerator == 0 || signal.vSyncFreq.Denominator == 0) {
            // Журнал — не переводится.
            problem = "монитор повёрнут или не построчный — строки стимула не считаются";
            break;
        }
        period = static_cast<core::Nanoseconds>(1e9 * signal.vSyncFreq.Denominator /
                                                signal.vSyncFreq.Numerator);
        scan = {.vblank = 0,
                .period = period,
                .total_rows = static_cast<int>(signal.totalSize.cy),
                .active_rows = static_cast<int>(signal.activeSize.cy)};
        return;
    }
    if (problem.empty()) problem = "монитор окна не найден в QueryDisplayConfig";  // не переводится
}

DisplayTiming::DisplayTiming(SDL_Window* window, SDL_Renderer* renderer)
    : impl_(std::make_unique<Impl>()) {
    impl_->window = window;
    impl_->renderer = renderer;
    if (window != nullptr)
        impl_->hwnd = static_cast<HWND>(SDL_GetPointerProperty(
            SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (window != nullptr) impl_->read_display();
}

DisplayTiming::~DisplayTiming() = default;

bool DisplayTiming::active() const {
    return impl_->renderer != nullptr && impl_->swap_chain() != nullptr;
}

std::string DisplayTiming::problem() const {
    if (!active()) return "рендер не Direct3D 11 — вывод кадра не меряется";  // не переводится
    return impl_->problem;
}

void DisplayTiming::update_display() {
    if (impl_->window != nullptr) impl_->read_display();
}

void DisplayTiming::presented(core::Nanoseconds presented_at, double row_offset, double row_scale) {
    Impl& m = *impl_;
    IDXGISwapChain1* chain = m.renderer != nullptr ? m.swap_chain() : nullptr;
    if (chain == nullptr) return;
    if (chain != m.chain) {
        m.forget();
        m.chain = chain;
    }
    UINT id = 0;
    if (FAILED(chain->GetLastPresentCount(&id))) return;
    // Строка окна — в строку кадра монитора: окно на рабочем столе, рабочий
    // стол — в видимые строки сигнала (масштаб видеокарты).
    POINT origin{0, 0};
    if (m.hwnd != nullptr) ClientToScreen(m.hwnd, &origin);
    const double k = m.scan.known() && m.monitor_height > 0
                         ? static_cast<double>(m.scan.active_rows) / m.monitor_height
                         : 1.0;
    if (m.pending.size() >= kMaxPending) m.pending.pop_front();
    m.pending.push_back({.id = id,
                         .presented_at = presented_at,
                         .row_offset = (origin.y - m.monitor_top + row_offset) * k,
                         .row_scale = row_scale * k});
}

std::vector<core::FrameDisplay> DisplayTiming::poll() {
    Impl& m = *impl_;
    std::vector<core::FrameDisplay> out;
    IDXGISwapChain1* chain = m.renderer != nullptr ? m.swap_chain() : nullptr;
    if (chain == nullptr || chain != m.chain || m.pending.empty() || m.period == 0) return out;
    DXGI_FRAME_STATISTICS stats{};
    const HRESULT hr = chain->GetFrameStatistics(&stats);
    if (hr == DXGI_ERROR_FRAME_STATISTICS_DISJOINT) {
        // Начало ряда или смена режима: прежние номера не сравнить.
        m.last_id.reset();
        return out;
    }
    if (FAILED(hr)) return out;
    const core::Nanoseconds sync = Impl::ticks_of(stats.SyncQPCTime.QuadPart);
    const auto refresh_at = [&](UINT refresh) {
        const auto ahead = static_cast<std::int32_t>(refresh - stats.SyncRefreshCount);
        return sync + static_cast<core::Nanoseconds>(ahead) * m.period;
    };
    while (!m.pending.empty() && m.pending.front().id <= stats.PresentCount) {
        const Impl::Pending p = m.pending.front();
        m.pending.pop_front();
        // Кадр — последний выведенный или между ним и прошлым известным, если
        // кадры шли по одному на обновление; иначе — не известно.
        std::optional<UINT> refresh;
        if (p.id == stats.PresentCount) {
            refresh = stats.PresentRefreshCount;
        } else if (m.last_id && *m.last_id < p.id &&
                   stats.PresentCount - *m.last_id == stats.PresentRefreshCount - m.last_refresh) {
            refresh = m.last_refresh + (p.id - *m.last_id);
        }
        if (!refresh) continue;
        const core::Nanoseconds vblank = refresh_at(*refresh);
        const core::Nanoseconds out_at = std::max(p.presented_at, vblank);
        if (out_at - p.presented_at > kMaxOutDelay) continue;
        core::Scanout scan = m.scan;
        scan.vblank = vblank;
        out.push_back({.presented_at = p.presented_at,
                       .out_at = out_at,
                       .scan = scan,
                       .row_offset = p.row_offset,
                       .row_scale = p.row_scale});
    }
    m.last_id = stats.PresentCount;
    m.last_refresh = stats.PresentRefreshCount;
    return out;
}

core::Scanout DisplayTiming::scanout() const {
    return impl_->scan;
}

}  // namespace aim::platform
