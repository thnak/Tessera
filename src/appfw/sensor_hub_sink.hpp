// SPDX-License-Identifier: MIT
//
// The producer half of `SensorHubImpl`: the `SensorSink` the back end delivers to, and the
// coalesced completion post. Split from sensor_hub.cpp because the sink is the one component
// that runs on the back end's thread under the seam contract (sensor.hpp contract 2): it copies
// the sample in and posts at most one wake per burst, and touches no observable, no back end and
// no heap. The sink is a member of the impl (`SensorHubImpl::sink`), so its lifetime is the
// impl's; the back end's borrowed reference to it is valid exactly as long as the impl lives,
// which every stream subscription and queued completion also keeps true.
#pragma once

#include "tessera/appfw/sensor_hub_detail.hpp"

#include <atomic>
#include <memory>

namespace tessera::appfw::detail {

// The hub's sink. `on_sample`/`on_error` run on the back-end thread and do the two cheapest
// things the seam allows: copy into the ring / the pending-error deque, and post one coalesced
// wake. They never touch an observable or call the back end. It is the impl's nested type
// (`SensorHubImpl::HubSink`) so `sink_` in the impl needs no second primary type per header
// beyond the forward declaration the detail header already carries.
class SensorHubImpl::HubSink final : public SensorSink {
public:
    explicit HubSink(SensorHubImpl& owner) noexcept
        : owner_(&owner) {}

    void on_sample(const SensorSample& sample) override {
        owner_->sink_sample(sample);
    }

    void on_error(SensorKind kind, const SensorError& error) override {
        owner_->sink_error(kind, error);
    }

private:
    SensorHubImpl* owner_ = nullptr;
};

// Posts the one coalesced completion for `kind`: the sink sets `drain_posted` on the producer
// thread; the closure clears it on the UI thread before draining, so a sample arriving mid-drain
// re-posts. The closure holds the impl by `shared_ptr` (captured), so a queued wake can never
// dangle past hub destruction — the same keep-alive `PermissionService`'s in-flight answers use.
// A full queue drops the post and clears the flag; the next sample (or an explicit `pump()`)
// re-posts, which is the correct back-pressure read for a latest-value sensor.
inline void post_drain(SensorHubImpl& impl, SensorKind kind) {
    SensorHubImpl::KindState& slot = impl.kinds_[impl.kind_index(kind)];
    if (slot.drain_posted.exchange(true, std::memory_order_acq_rel)) {
        return; // already posted: this burst is one wake
    }
    std::shared_ptr<SensorHubImpl> self;
    try {
        self = impl.shared_from_this();
    } catch (...) {
        slot.drain_posted.store(false, std::memory_order_release);
        return;
    }
    const bool posted =
        impl.completions_->post(runtime::CompletionPriority::Visible, [self, kind]() mutable {
            SensorHubImpl::KindState& drained = self->kinds_[self->kind_index(kind)];
            drained.drain_posted.store(false, std::memory_order_release);
            // Errors surface even when the ring is empty (a device-removal wake).
            self->drain_errors();
            self->drain_kind(kind);
        });
    if (!posted) {
        slot.drain_posted.store(false, std::memory_order_release);
    }
}

// Whether the hub currently has `kind` delivering, for `SensorBackendHub::is_running`. The
// impl's atomic mirror of the back-end state is the authority the lifecycle policy branches on
// (spec section 8), kept equal to the back end's by `reconcile`/`sink_error`, so the hub can
// answer on the UI thread without a platform call.
[[nodiscard]] inline bool backend_running(const SensorHubImpl& impl, SensorKind kind) noexcept {
    return impl.kinds_[impl.kind_index(kind)].running.load(std::memory_order_acquire);
}

} // namespace tessera::appfw::detail
