// SPDX-License-Identifier: MIT
//
// The `SensorHub` forwarding face and `StreamSubscription` release (sensor_hub.hpp) over the
// shared impl in sensor_hub.cpp. Split from the impl TU at its 500-line hard limit: this half is
// plumbing (forwarding, clamping a kind index into a cell), the other is behaviour.

#include "sensor_hub_sink.hpp"
#include "tessera/appfw/sensor_hub.hpp"

#include <algorithm>
#include <utility>

namespace tessera::appfw {

// --- SensorHub::StreamSubscription (releases through the shared impl) ---------------------------

void SensorHub::StreamSubscription::unsubscribe() noexcept {
    if (id_ == 0 || !impl_) {
        id_ = 0;
        return;
    }
    const SensorKind kind = kind_;
    const std::uint64_t id = id_;
    id_ = 0;
    impl_->release_stream(kind, id);
    impl_.reset();
}

// --- SensorBackendHub forwarding face -----------------------------------------------------------

SensorBackendHub::SensorBackendHub(SensorBackend& backend, runtime::CompletionQueue& completions,
                                   ui::UpdateScheduler& scheduler, SensorHubConfig config,
                                   PermissionService* permissions)
    : impl_(std::make_shared<detail::SensorHubImpl>(backend, completions, scheduler, config,
                                                    permissions)) {}

SensorBackendHub::~SensorBackendHub() = default;

void SensorBackendHub::start(SensorKind kind, double rate_hz) {
    impl_->start(kind, rate_hz);
}

void SensorBackendHub::start(std::string_view kind, double rate_hz) {
    SensorKind parsed = SensorKind::Accelerometer;
    if (!sensor_from_name(kind, parsed)) {
        impl_->error_cell_.set("unknown-kind");
        return;
    }
    impl_->start(parsed, rate_hz);
}

void SensorBackendHub::stop(SensorKind kind) {
    impl_->stop(kind);
}

void SensorBackendHub::stop(std::string_view kind) {
    SensorKind parsed = SensorKind::Accelerometer;
    if (sensor_from_name(kind, parsed)) {
        impl_->stop(parsed);
    }
}

void SensorBackendHub::request_fix() {
    impl_->request_fix();
}

void SensorBackendHub::refresh() {
    impl_->request_fix();
}

void SensorBackendHub::on_app_state(AppState state) {
    impl_->on_app_state(state);
}

void SensorBackendHub::pump() {
    impl_->pump();
}

Observable<SensorSample>& SensorBackendHub::latest(SensorKind kind) noexcept {
    const SensorKind safe = static_cast<SensorKind>(
        std::clamp(static_cast<std::size_t>(static_cast<std::uint8_t>(kind)), std::size_t{0},
                   kSensorCount - 1));
    return impl_->kinds_[static_cast<std::size_t>(static_cast<std::uint8_t>(safe))].latest_cell;
}

Observable<GeoPosition>& SensorBackendHub::geolocation() noexcept {
    return impl_->geolocation_cell_;
}

std::optional<SensorSample> SensorBackendHub::latest_value(SensorKind kind) const {
    if (!impl_->kind_valid(kind)) {
        return std::nullopt;
    }
    const detail::SensorHubImpl::KindState& slot =
        impl_->kinds_[static_cast<std::size_t>(static_cast<std::uint8_t>(kind))];
    if (!slot.has_retained) {
        return std::nullopt;
    }
    return slot.retained;
}

Observable<double>& SensorBackendHub::latitude() noexcept {
    return impl_->latitude_cell_;
}

Observable<double>& SensorBackendHub::longitude() noexcept {
    return impl_->longitude_cell_;
}

Observable<double>& SensorBackendHub::altitude() noexcept {
    return impl_->altitude_cell_;
}

Observable<double>& SensorBackendHub::accuracy() noexcept {
    return impl_->accuracy_cell_;
}

Observable<double>& SensorBackendHub::heading() noexcept {
    return impl_->heading_cell_;
}

Observable<double>& SensorBackendHub::speed() noexcept {
    return impl_->speed_cell_;
}

Observable<bool>& SensorBackendHub::has_fix() noexcept {
    return impl_->has_fix_cell_;
}

SensorHub::StreamSubscription
SensorBackendHub::subscribe_stream(SensorKind kind, StreamCallback callback, void* context) {
    return impl_->subscribe_stream(kind, callback, context);
}

Observable<std::string>& SensorBackendHub::state(SensorKind kind) noexcept {
    const SensorKind safe = static_cast<SensorKind>(
        std::clamp(static_cast<std::size_t>(static_cast<std::uint8_t>(kind)), std::size_t{0},
                   kSensorCount - 1));
    return impl_->kinds_[static_cast<std::size_t>(static_cast<std::uint8_t>(safe))].state_cell;
}

Observable<std::string>& SensorBackendHub::state(std::string_view kind) noexcept {
    SensorKind parsed = SensorKind::Accelerometer;
    if (!sensor_from_name(kind, parsed)) {
        // The TSX keyed read of an unknown kind is an idle cell, never a crash; the refused
        // `start` is what reports the typo, in `error()`.
        return impl_->kinds_[0].state_cell;
    }
    return state(parsed);
}

Observable<std::string>& SensorBackendHub::error() noexcept {
    return impl_->error_cell_;
}

Observable<std::uint64_t>& SensorBackendHub::dropped(SensorKind kind) noexcept {
    const SensorKind safe = static_cast<SensorKind>(
        std::clamp(static_cast<std::size_t>(static_cast<std::uint8_t>(kind)), std::size_t{0},
                   kSensorCount - 1));
    return impl_->kinds_[static_cast<std::size_t>(static_cast<std::uint8_t>(safe))].dropped_cell;
}

Observable<std::uint64_t>& SensorBackendHub::accepted(SensorKind kind) noexcept {
    const SensorKind safe = static_cast<SensorKind>(
        std::clamp(static_cast<std::size_t>(static_cast<std::uint8_t>(kind)), std::size_t{0},
                   kSensorCount - 1));
    return impl_->kinds_[static_cast<std::size_t>(static_cast<std::uint8_t>(safe))].accepted_cell;
}

Observable<int>& SensorBackendHub::dropped_total() noexcept {
    return impl_->dropped_total_cell_;
}

bool SensorBackendHub::is_running(SensorKind kind) const noexcept {
    return impl_->kind_valid(kind) && backend_running(*impl_, kind);
}

double SensorBackendHub::granted_rate(SensorKind kind) const noexcept {
    if (!impl_->kind_valid(kind)) {
        return 0.0;
    }
    return impl_->kinds_[static_cast<std::size_t>(static_cast<std::uint8_t>(kind))].granted_rate_hz;
}

bool SensorBackendHub::supports(SensorKind kind) const noexcept {
    return impl_->kind_valid(kind) && impl_->capabilities_.supports(kind);
}

SensorBackendCapabilities SensorBackendHub::capabilities() const {
    return impl_->capabilities_;
}

void SensorBackendHub::refresh_capabilities() {
    impl_->refresh_capabilities();
}

} // namespace tessera::appfw
