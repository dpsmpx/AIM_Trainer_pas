// Системы без своего потока сырого ввода (D-24): время клика — из события SDL.

#include "platform/raw_mouse.h"

namespace aim::platform {

struct RawMouse::Impl {
    std::string problem = "свой поток сырого ввода — только на Windows (D-24)";  // не переводится
};

RawMouse::RawMouse() : impl_(std::make_unique<Impl>()) {}

RawMouse::~RawMouse() = default;

bool RawMouse::active() const {
    return false;
}

std::string RawMouse::problem() const {
    return impl_->problem;
}

void RawMouse::stop() {}

void RawMouse::drain(std::vector<core::RawPress>& /*out*/) {}

core::RawMotion RawMouse::motion() const {
    return {};
}

std::optional<core::Nanoseconds> RawMouse::polling_period() const {
    return std::nullopt;
}

void RawMouse::watch(bool /*on*/) {}

void RawMouse::drain_reports(std::vector<core::RawReport>& /*out*/) {}

bool RawMouse::wait_for_press(core::Nanoseconds /*timeout*/) {
    return false;
}

}  // namespace aim::platform
