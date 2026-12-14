// SPDX-License-Identifier: MIT
//
// `SensorBackendHub` and `SensorHubImpl` (sensor_hub.hpp / sensor_hub_detail.hpp):
// `SensorBackendHub` is a thin forwarding face so the shared impl can outlive it (in-flight
// completions, stream subscriptions released late); everything with behaviour is in the impl.

#include "sensor_hub_sink.hpp"
#include "tessera/appfw/permission_service.hpp"
#include "tessera/appfw/sensor_hub.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace tessera::appfw {
namespace detail {
namespace {

[[nodiscard]] double optional_or_nan(const std::optional<double>& value) noexcept {
    return value.has_value() ? *value : std::numeric_limits<double>::quiet_NaN();
}

[[nodiscard]] std::size_t sensor_index(SensorKind kind) noexcept {
    return static_cast<std::size_t>(static_cast<std::uint8_t>(kind));
}

} // namespace

SensorHubImpl::HubSink& SensorHubImpl::sink() noexcept {
    return *sink_;
}

SensorHubImpl::SensorHubImpl(SensorBackend& backend, runtime::CompletionQueue& completions,
                             ui::UpdateScheduler& scheduler, SensorHubConfig config,
                             PermissionService* permissions)
    : backend_(&backend),
      completions_(&completions),
      permissions_(permissions),
      config_(config),
      kinds_{
          KindState(scheduler, config.ring_capacity), KindState(scheduler, config.ring_capacity),
          KindState(scheduler, config.ring_capacity), KindState(scheduler, config.ring_capacity),
          KindState(scheduler, config.ring_capacity),
      },
      geolocation_cell_(scheduler, GeoPosition{}),
      latitude_cell_(scheduler, std::numeric_limits<double>::quiet_NaN()),
      longitude_cell_(scheduler, std::numeric_limits<double>::quiet_NaN()),
      altitude_cell_(scheduler, std::numeric_limits<double>::quiet_NaN()),
      accuracy_cell_(scheduler, 0.0),
      heading_cell_(scheduler, std::numeric_limits<double>::quiet_NaN()),
      speed_cell_(scheduler, std::numeric_limits<double>::quiet_NaN()),
      has_fix_cell_(scheduler, false),
      error_cell_(scheduler, std::string{}),
      dropped_total_cell_(scheduler, 0) {
    sink_ = std::make_unique<HubSink>(*this);
    capabilities_ = backend_->capabilities();
    for (std::size_t index = 0; index < kSensorCount; ++index) {
        const auto kind = static_cast<SensorKind>(index);
        if (!capabilities_.supports(kind)) {
            set_state(kind, "unsupported");
        }
    }
}

void SensorHubImpl::set_state(SensorKind kind, std::string_view word) {
    KindState& slot = kinds_[sensor_index(kind)];
    slot.state_word = std::string(word);
    slot.state_cell.set(std::string(word));
}

bool SensorHubImpl::permissions_block(SensorKind kind) {
    if (!sensor_is_geolocation(kind) || permissions_ == nullptr) {
        return false;
    }
    // The gate refreshes so a Settings change while backgrounded is honoured, then reads the
    // cached state. `.status()` alone would be a stale answer after such a change.
    (void)permissions_->refresh();
    return permissions_->status(Permission::Location) != PermissionState::Granted;
}

void SensorHubImpl::start(SensorKind kind, double rate_hz) {
    if (!kind_valid(kind)) {
        error_cell_.set("unknown-kind");
        return;
    }
    KindState& slot = kinds_[sensor_index(kind)];
    if (!sensor_rate_valid(rate_hz)) {
        error_cell_.set(sensor_hub_error_token(kind, "invalid-rate"));
        set_state(kind, "error");
        return;
    }
    if (!capabilities_.supports(kind)) {
        error_cell_.set(sensor_hub_error_token(kind, "unsupported"));
        set_state(kind, "unsupported");
        return;
    }
    if (terminated_) {
        error_cell_.set(sensor_hub_error_token(kind, "platform"));
        return;
    }
    slot.requested_rate_hz = rate_hz;
    ++slot.explicit_holds;
    if (suspended_) {
        // Held, not started: the resume path starts it (spec section 8).
        set_state(kind, "paused");
        return;
    }
    reconcile(kind);
}

void SensorHubImpl::stop(SensorKind kind) {
    if (!kind_valid(kind)) {
        return;
    }
    KindState& slot = kinds_[sensor_index(kind)];
    if (slot.explicit_holds > 0) {
        --slot.explicit_holds;
    }
    reconcile(kind);
}

void SensorHubImpl::request_fix() {
    constexpr SensorKind kGeolocation = SensorKind::Geolocation;
    KindState& slot = kinds_[sensor_index(kGeolocation)];
    if (terminated_) {
        error_cell_.set("geolocation:platform");
        return;
    }
    if (!capabilities_.supports(kGeolocation)) {
        error_cell_.set("geolocation:unsupported");
        set_state(kGeolocation, "unsupported");
        return;
    }
    if (permissions_block(kGeolocation)) {
        error_cell_.set("geolocation:permission-denied");
        set_state(kGeolocation, "permission-denied");
        return;
    }
    if (const std::optional<SensorSample> known = backend_->last_known(kGeolocation);
        known.has_value()) {
        apply_latest(kGeolocation, *known);
    }
    if (suspended_) {
        slot.fix_pending = true;
        set_state(kGeolocation, "paused");
        return;
    }
    slot.fix_pending = true;
    reconcile(kGeolocation);
}

void SensorHubImpl::on_app_state(AppState state) {
    if (state == AppState::Suspended) {
        if (suspended_ || terminated_) {
            return;
        }
        suspended_ = true;
        for (std::size_t index = 0; index < kSensorCount; ++index) {
            const auto kind = static_cast<SensorKind>(index);
            KindState& slot = kinds_[index];
            if (slot.running.load(std::memory_order_acquire)) {
                backend_->stop(kind);
            }
            slot.running.store(false, std::memory_order_release);
            slot.granted_rate_hz = 0.0;
            if (need(slot)) {
                set_state(kind, "paused");
            }
        }
        return;
    }
    if (state == AppState::Terminating || state == AppState::Terminated) {
        terminated_ = true;
        suspended_ = false;
        for (std::size_t index = 0; index < kSensorCount; ++index) {
            const auto kind = static_cast<SensorKind>(index);
            KindState& slot = kinds_[index];
            if (slot.running.load(std::memory_order_acquire)) {
                backend_->stop(kind);
            }
            slot.running.store(false, std::memory_order_release);
            slot.granted_rate_hz = 0.0;
            slot.fix_pending = false;
            set_state(kind, "idle");
        }
        return;
    }
    if (suspended_) {
        suspended_ = false;
        refresh_capabilities();
        for (std::size_t index = 0; index < kSensorCount; ++index) {
            reconcile(static_cast<SensorKind>(index));
        }
    }
}

void SensorHubImpl::refresh_capabilities() {
    capabilities_ = backend_->capabilities();
    for (std::size_t index = 0; index < kSensorCount; ++index) {
        const auto kind = static_cast<SensorKind>(index);
        KindState& slot = kinds_[index];
        if (slot.state_word == "unsupported" && capabilities_.supports(kind)) {
            set_state(kind, "idle");
        } else if (slot.state_word != "unsupported" && !capabilities_.supports(kind) &&
                   !slot.running.load(std::memory_order_acquire)) {
            set_state(kind, "unsupported");
        }
    }
}

SensorHub::StreamSubscription SensorHubImpl::subscribe_stream(SensorKind kind,
                                                              SensorHub::StreamCallback callback,
                                                              void* context) {
    auto self = shared_from_this();
    if (!kind_valid(kind) || callback == nullptr) {
        return SensorHub::StreamSubscription{std::move(self), kind, 0};
    }
    KindState& slot = kinds_[sensor_index(kind)];
    const std::uint64_t id = next_stream_id_++;
    slot.streams.push_back(SensorStreamSlot{id, callback, context});
    ++slot.stream_count;
    if (suspended_) {
        set_state(kind, "paused");
    } else {
        reconcile(kind);
    }
    return SensorHub::StreamSubscription{std::move(self), kind, id};
}

void SensorHubImpl::release_stream(SensorKind kind, std::uint64_t id) noexcept {
    if (id == 0 || !kind_valid(kind)) {
        return;
    }
    KindState& slot = kinds_[sensor_index(kind)];
    for (SensorStreamSlot& entry : slot.streams) {
        if (entry.id == id) {
            entry.id = 0;
            entry.callback = nullptr;
            entry.context = nullptr;
            if (slot.stream_count > 0) {
                --slot.stream_count;
            }
            break;
        }
    }
    if (!slot.delivering) {
        std::erase_if(slot.streams, [](const SensorStreamSlot& entry) { return entry.id == 0; });
    }
    reconcile(kind);
}

void SensorHubImpl::reconcile(SensorKind kind) {
    KindState& slot = kinds_[sensor_index(kind)];
    const bool running = slot.running.load(std::memory_order_acquire);
    if (terminated_) {
        if (running) {
            backend_->stop(kind);
            slot.running.store(false, std::memory_order_release);
            slot.granted_rate_hz = 0.0;
            set_state(kind, "idle");
        }
        return;
    }
    if (suspended_) {
        if (running) {
            backend_->stop(kind);
            slot.running.store(false, std::memory_order_release);
            slot.granted_rate_hz = 0.0;
        }
        if (need(slot)) {
            set_state(kind, "paused");
        }
        return;
    }
    if (!need(slot)) {
        if (running) {
            backend_->stop(kind);
            slot.running.store(false, std::memory_order_release);
            slot.granted_rate_hz = 0.0;
            set_state(kind, capabilities_.supports(kind) ? "idle" : "unsupported");
        }
        return;
    }
    if (!capabilities_.supports(kind)) {
        error_cell_.set(sensor_hub_error_token(kind, "unsupported"));
        set_state(kind, "unsupported");
        return;
    }
    if (permissions_block(kind)) {
        error_cell_.set(sensor_hub_error_token(kind, "permission-denied"));
        set_state(kind, "permission-denied");
        return;
    }
    if (running) {
        return;
    }
    auto granted = backend_->start(kind, effective_rate(slot, kind), sink());
    if (!granted.has_value()) {
        note_error(kind, granted.error());
        return;
    }
    slot.granted_rate_hz = *granted;
    slot.running.store(true, std::memory_order_release);
    slot.error_reported = false;
    error_cell_.set(std::string{});
    set_state(kind, "running");
}

void SensorHubImpl::note_error(SensorKind kind, const SensorError& error) {
    std::string_view token =
        error.detail.empty() ? sensor_error_kind_name(error.kind) : std::string_view(error.detail);
    error_cell_.set(sensor_hub_error_token(kind, token));
    if (error.kind == SensorErrorKind::PermissionDenied) {
        set_state(kind, "permission-denied");
    } else if (error.kind == SensorErrorKind::Unsupported) {
        set_state(kind, "unsupported");
    } else {
        set_state(kind, "error");
    }
}

void SensorHubImpl::apply_latest(SensorKind kind, const SensorSample& sample) {
    KindState& slot = kinds_[sensor_index(kind)];
    slot.latest_cell.set(sample);
    if (!sensor_is_geolocation(kind)) {
        return;
    }
    const GeoPosition& geo = sample.geo;
    geolocation_cell_.set(geo);
    latitude_cell_.set(geo.latitude_deg);
    longitude_cell_.set(geo.longitude_deg);
    altitude_cell_.set(optional_or_nan(geo.altitude_m));
    accuracy_cell_.set(geo.accuracy_m);
    heading_cell_.set(optional_or_nan(geo.heading_deg));
    speed_cell_.set(optional_or_nan(geo.speed_mps));
    has_fix_cell_.set(true);
    slot.retained = sample;
    slot.has_retained = true;
}

void SensorHubImpl::drain_errors() {
    while (!pending_errors_.empty()) {
        PendingError pending = std::move(pending_errors_.front());
        pending_errors_.pop_front();
        note_error(pending.kind, pending.error);
    }
}

void SensorHubImpl::pump() {
    // Errors first: a drain that follows a mid-stream failure must not publish samples the
    // failure already invalidated ahead of the error cell.
    drain_errors();
    for (std::size_t index = 0; index < kSensorCount; ++index) {
        drain_kind(static_cast<SensorKind>(index));
    }
}

void SensorHubImpl::drain_kind(SensorKind kind) {
    KindState& slot = kinds_[sensor_index(kind)];
    std::array<SensorSample, kSensorHubRingCapacity> batch{};
    const std::size_t ring_capacity = slot.ring.capacity();
    const std::size_t count = slot.ring.drain(std::span<SensorSample>(batch.data(), ring_capacity));
    if (count == 0) {
        return;
    }
    const std::span<const SensorSample> samples(batch.data(), count);

    slot.accepted_cell.set(slot.accepted_cell.get() + count);
    slot.dropped_cell.set(slot.ring.dropped());
    std::uint64_t total_dropped = 0;
    for (const KindState& any : kinds_) {
        total_dropped += any.dropped_cell.get();
    }
    const int total_capped =
        total_dropped > static_cast<std::uint64_t>(std::numeric_limits<int>::max())
            ? std::numeric_limits<int>::max()
            : static_cast<int>(total_dropped);
    dropped_total_cell_.set(total_capped);

    // Latest first (spec section 8): the newest drained sample coalesces into one observable
    // notification per drain, carrying the newest value.
    apply_latest(kind, samples.back());

    // One-shot fix: the first live sample completes it; stop unless still needed.
    if (slot.fix_pending) {
        slot.fix_pending = false;
        reconcile(kind);
    }

    if (slot.streams.empty() || slot.stream_count == 0) {
        return;
    }
    slot.delivering = true;
    const std::size_t registered = slot.streams.size();
    for (std::size_t index = 0; index < registered; ++index) {
        if (index >= slot.streams.size()) {
            break;
        }
        SensorStreamSlot& entry = slot.streams[index];
        if (entry.id == 0 || entry.callback == nullptr) {
            continue;
        }
        // Read the fields first: the callback may unsubscribe itself (or a later subscriber),
        // which nulls this slot while `batch` — the caller's stack buffer — stays valid.
        const auto callback = entry.callback;
        void* const context = entry.context;
        callback(context, samples);
    }
    slot.delivering = false;
    std::erase_if(slot.streams, [](const SensorStreamSlot& entry) { return entry.id == 0; });
    if (slot.stream_count == 0) {
        reconcile(kind);
    }
}

void SensorHubImpl::sink_sample(const SensorSample& sample) {
    if (!kind_valid(sample.kind)) {
        return;
    }
    KindState& slot = kinds_[sensor_index(sample.kind)];
    slot.retained = sample;
    slot.has_retained = true;
    (void)slot.ring.push(sample);
    post_drain(*this, sample.kind);
}

void SensorHubImpl::sink_error(SensorKind kind, const SensorError& error) {
    if (!kind_valid(kind)) {
        return;
    }
    KindState& slot = kinds_[sensor_index(kind)];
    slot.running.store(false, std::memory_order_release);
    slot.error_reported = true;
    pending_errors_.push_back(PendingError{kind, error});
    post_drain(*this, kind);
}

} // namespace detail

} // namespace tessera::appfw
