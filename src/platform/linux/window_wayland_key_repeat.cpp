// SPDX-License-Identifier: MIT

#include "window_wayland_key_repeat.hpp"

#include <cmath>

namespace tessera::hal::wayland {
namespace {

constexpr double kMillisecondsPerSecond = 1000.0;

} // namespace

void KeyRepeater::configure(std::int32_t rate_per_second, std::int32_t delay_ms) noexcept {
    interval_ = rate_per_second > 0 ? 1.0 / static_cast<double>(rate_per_second) : 0.0;
    delay_ = delay_ms > 0 ? static_cast<double>(delay_ms) / kMillisecondsPerSecond : 0.0;
    if (interval_ == 0.0) {
        cancel();
    }
}

void KeyRepeater::press(std::uint32_t code, double now_seconds) noexcept {
    if (interval_ == 0.0) {
        return;
    }
    active_ = true;
    code_ = code;
    next_ = now_seconds + delay_;
}

void KeyRepeater::release(std::uint32_t code) noexcept {
    if (active_ && code_ == code) {
        cancel();
    }
}

void KeyRepeater::cancel() noexcept {
    active_ = false;
}

int KeyRepeater::take_due(double now_seconds) noexcept {
    if (!active_ || !(now_seconds >= next_)) {
        return 0;
    }
    const double elapsed = std::floor((now_seconds - next_) / interval_) + 1.0;
    if (elapsed > static_cast<double>(kMaxBurst)) {
        next_ = now_seconds + interval_;
        return kMaxBurst;
    }
    next_ += elapsed * interval_;
    return static_cast<int>(elapsed);
}

} // namespace tessera::hal::wayland
