// SPDX-License-Identifier: MIT
//
// Availability handle for per-service stop/restart (ADR-138 section 9.2, issue #1788).
//
// A P4 service may be stopped and restarted by its owner while components keep running. A
// component's `useService<T>()` resolution is a cached pointer (ADR-050 section 3 item 5), so it
// cannot notice a stopped service by itself. This is the "may be absent" form: the composition
// root passes one `ServiceAvailability` cell to both the service registration and the
// `ServiceContext` entry; the runner flips it false while the service is not Started, and
// `ServiceContext::find<T>()` / `ServiceContext::handle<T>()` report the service as unavailable
// while it is false. A P4 service therefore must be consumed through a handle that reports
// availability, never as a required useService dependency.

#pragma once

#include "tessera/appfw/service_id.hpp"

#include <atomic>

namespace tessera::appfw {

// One service's published availability. UI-thread state in practice (the runner and components
// share the UI thread); atomics keep a read from a producer thread well-defined and cost one
// relaxed/acquire load per check. Default false until the runner observes the service Started.
class ServiceAvailability {
public:
    ServiceAvailability() noexcept = default;

    ServiceAvailability(const ServiceAvailability&) = delete;
    ServiceAvailability& operator=(const ServiceAvailability&) = delete;

    [[nodiscard]] bool available() const noexcept {
        return available_.load(std::memory_order_acquire);
    }

    void set_available(bool value) noexcept {
        available_.store(value, std::memory_order_release);
    }

private:
    std::atomic<bool> available_{false};
};

// A nullable, availability-aware reference to a provided service. Copies are cheap (two pointers)
// and contain no registry lookup; a component can hold one and ask `available()`/`get()` per use.
// Without an availability cell (the pre-#1788 form) the handle is available whenever the service
// pointer is non-null, which keeps every existing `ServiceContext` caller unchanged.
template<ProvidedService T> class ServiceHandle {
public:
    ServiceHandle() noexcept = default;
    ServiceHandle(T* service, const ServiceAvailability* availability) noexcept
        : service_(service),
          availability_(availability) {}

    [[nodiscard]] bool available() const noexcept {
        return service_ != nullptr && (availability_ == nullptr || availability_->available());
    }

    // Null while the service is stopped or was never provided.
    [[nodiscard]] T* get() const noexcept {
        return available() ? service_ : nullptr;
    }

    [[nodiscard]] T* operator->() const noexcept {
        return get();
    }

    [[nodiscard]] T& operator*() const noexcept {
        return *service_;
    }

    explicit operator bool() const noexcept {
        return available();
    }

    [[nodiscard]] T* raw() const noexcept {
        return service_;
    }

private:
    T* service_ = nullptr;
    const ServiceAvailability* availability_ = nullptr;
};

} // namespace tessera::appfw
