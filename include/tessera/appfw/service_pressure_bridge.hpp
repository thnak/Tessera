// SPDX-License-Identifier: MIT
//
// `ServiceUnloadBridge`: the composition-root glue between a restartable P4 service and the
// memory-pressure protocol (docs/specs/heavy-memory-v1.md section 7, ADR-138 section 9.2).
//
// The `PressureRegistry` never stops anything itself: it asks sinks and the sink's owner acts.
// This bridge is that owner for a P4 service: it registers a `PressureSink` declaring
// `ReclaimPriority::P4` + `restartable` and routes the `Unload` rung to
// `ServiceRunner::stop_service(service)`. Lower rungs are delegated to the service's own relieve
// callback when supplied. It stops nothing else and never restarts anything: the app decides when
// to call `restart_service` (for example after pressure clears).
//
// Lifetime/threading: constructed and attached by the composition root on the UI thread, like the
// registry. The registry borrows the bridge through the sink callbacks, so the bridge must outlive
// its registration (its destructor detaches first). `live_bytes` and `relieve`, when supplied, are
// called synchronously by `PressureRegistry::relieve` on the owning thread. The stop itself is
// posted to the runner's completion queue (no service code runs inside `relieve`).

#pragma once

#include "tessera/appfw/pressure_registry.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/appfw/service_runner.hpp"

#include <cstdint>
#include <functional>
#include <string_view>

namespace tessera::appfw {

class ServiceUnloadBridge {
public:
    // `runner`, `service` and `name` are borrowed. `live_bytes` reports the service's current live
    // bytes to the registry (empty reports 0); `relieve` handles the non-Unload rungs (empty
    // reports 0). The bridge supplies the P4/restartable declaration itself.
    ServiceUnloadBridge(ServiceRunner& runner, ServiceId service, std::string_view name,
                        std::function<std::uint64_t()> live_bytes = {},
                        std::function<std::uint64_t(ReclaimRung)> relieve = {});
    ~ServiceUnloadBridge();

    ServiceUnloadBridge(const ServiceUnloadBridge&) = delete;
    ServiceUnloadBridge& operator=(const ServiceUnloadBridge&) = delete;

    // Registers the P4 sink with `registry`. Idempotent while attached; detaches from any
    // previous registry first. Returns false when the registry refused the sink (capacity or an
    // invalid sink - an empty name).
    bool attach(PressureRegistry& registry);
    // Removes the sink (safe from inside its own `relieve` callback; the registry's snapshot rule
    // skips it for the rest of the pass).
    void detach() noexcept;
    [[nodiscard]] bool attached() const noexcept {
        return attached_;
    }
    [[nodiscard]] ServiceId service() const noexcept {
        return service_;
    }

    // The sink's live query and relieve answer. Calling `relieve(ReclaimRung::Unload)` drives
    // `ServiceRunner::stop_service`; the returned byte count is 0 because the stop is asynchronous
    // and the released bytes become visible through `live_bytes` once it reaches Stopped.
    [[nodiscard]] std::uint64_t live_bytes() const noexcept;
    [[nodiscard]] std::uint64_t relieve(ReclaimRung rung) noexcept;

    // Deterministic evidence for tests and diagnostics: Unload rungs seen, stop requests the
    // runner accepted and refused, and the last refusal error code (if any).
    [[nodiscard]] std::uint64_t unload_requests() const noexcept {
        return unload_requests_;
    }
    [[nodiscard]] std::uint64_t stop_accepted() const noexcept {
        return stop_accepted_;
    }
    [[nodiscard]] std::uint64_t stop_refused() const noexcept {
        return stop_refused_;
    }
    [[nodiscard]] ServiceErrorCode last_stop_error() const noexcept {
        return last_stop_error_;
    }

private:
    ServiceRunner* runner_ = nullptr;
    ServiceId service_{};
    std::string_view name_;
    std::function<std::uint64_t()> live_bytes_;
    std::function<std::uint64_t(ReclaimRung)> relieve_;
    PressureRegistration registration_;
    bool attached_ = false;
    std::uint64_t unload_requests_ = 0;
    std::uint64_t stop_accepted_ = 0;
    std::uint64_t stop_refused_ = 0;
    ServiceErrorCode last_stop_error_ = ServiceErrorCode::UnknownService;
};

} // namespace tessera::appfw
