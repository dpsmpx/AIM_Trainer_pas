// Системы без статистики кадров (D-75): вывода у кадров нет, вычета — тоже.

#include "platform/display_timing.h"

namespace aim::platform {

struct DisplayTiming::Impl {};

DisplayTiming::DisplayTiming(SDL_Window* /*window*/, SDL_Renderer* /*renderer*/)
    : impl_(std::make_unique<Impl>()) {}

DisplayTiming::~DisplayTiming() = default;

bool DisplayTiming::active() const {
    return false;
}

std::string DisplayTiming::problem() const {
    return "статистика кадров — только на Windows с Direct3D 11 (D-75)";  // не переводится
}

void DisplayTiming::update_display() {}

void DisplayTiming::presented(core::Nanoseconds /*presented_at*/, double /*row_offset*/,
                              double /*row_scale*/) {}

std::vector<core::FrameDisplay> DisplayTiming::poll() {
    return {};
}

core::Scanout DisplayTiming::scanout() const {
    return {};
}

}  // namespace aim::platform
