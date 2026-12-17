// SPDX-License-Identifier: MIT
//
// `ServiceUnloadBridge` implementation (docs/specs/heavy-memory-v1.md section 7). The bridge
// registers one P4/restartable sink; the Unload rung drives `ServiceRunner::stop_service` through
// the composition root, while the registry itself stays free of any runner or service dependency.

#include "tessera/appfw/service_pressure_bridge.hpp"

#include <utility>

namespace tessera::appfw {

ServiceUnloadBridge::ServiceUnloadBridge(ServiceRunner& runner, ServiceId service,
                                         std::string_view name,
                                         std::function<std::uint64_t()> live_bytes,
                                         std::function<std::uint64_t(ReclaimRung)> relieve)
    : runner_(&runner),
      service_(service),
      name_(name),
      live_bytes_(std::move(live_bytes)),
      relieve_(std::move(relieve)) {}

ServiceUnloadBridge::~ServiceUnloadBridge() {
    detach();
}

bool ServiceUnloadBridge::attach(PressureRegistry& registry) {
    detach();
    PressureSink sink;
    sink.name = name_;
    sink.priority = ReclaimPriority::P4;
    sink.restartable = true;
    sink.live_bytes = [this] { return live_bytes(); };
    sink.live_reclaimable_bytes = [this] { return live_bytes(); };
    sink.relieve = [this](ReclaimRung rung) { return relieve(rung); };
    auto registered = registry.register_sink(std::move(sink));
    if (!registered) {
        return false;
    }
    registration_ = std::move(*registered);
    attached_ = true;
    return true;
}

void ServiceUnloadBridge::detach() noexcept {
    registration_.unregister();
    attached_ = false;
}

std::uint64_t ServiceUnloadBridge::live_bytes() const noexcept {
    return live_bytes_ ? live_bytes_() : 0;
}

std::uint64_t ServiceUnloadBridge::relieve(ReclaimRung rung) noexcept {
    if (rung == ReclaimRung::Unload) {
        ++unload_requests_;
        if (runner_ == nullptr) {
            ++stop_refused_;
            return 0;
        }
        const auto stopped = runner_->stop_service(service_);
        if (stopped) {
            ++stop_accepted_;
        } else {
            ++stop_refused_;
            last_stop_error_ = stopped.error().code;
        }
        // The stop itself is asynchronous: the released bytes appear in `live_bytes` once the
        // runner reaches Stopped, not while the sink callback is still on the stack.
        return 0;
    }
    return relieve_ ? relieve_(rung) : 0;
}

} // namespace tessera::appfw
