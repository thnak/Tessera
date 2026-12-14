// SPDX-License-Identifier: MIT

#include "tessera/appfw/sensor_fake.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string_view>
#include <utility>

namespace tessera::appfw {
namespace {

SensorError make_error(SensorErrorKind kind, const char* detail) {
    return SensorError{kind, detail};
}

} // namespace

FakeSensorBackend::FakeSensorBackend(runtime::Clock& clock)
    : clock_(&clock) {
    // The desktop default: every kind in the set exists with no rate cap (event-driven). A test
    // that models a phone calls `set_max_rate`/`set_supported`, so the per-platform rows are
    // explicit rather than a default nobody reads.
    for (std::size_t index = 0; index < kSensorCount; ++index) {
        capabilities_.per_kind[index].supported = true;
        next_sequence_[index] = 1;
    }
}

void FakeSensorBackend::set_capabilities(SensorBackendCapabilities capabilities) noexcept {
    capabilities_ = capabilities;
}

void FakeSensorBackend::set_capability(SensorKind kind, SensorCapability capability) noexcept {
    capabilities_.per_kind[kind_index(kind)] = capability;
}

void FakeSensorBackend::set_supported(SensorKind kind, bool supported) noexcept {
    capabilities_.per_kind[kind_index(kind)].supported = supported;
}

void FakeSensorBackend::set_max_rate(SensorKind kind, double max_rate_hz) noexcept {
    capabilities_.per_kind[kind_index(kind)].max_rate_hz = max_rate_hz;
}

void FakeSensorBackend::fail_next_start(SensorError error, std::size_t n) {
    for (std::size_t index = 0; index < n; ++index) {
        start_failures_.push_back(std::move(error));
    }
}

void FakeSensorBackend::set_last_known(SensorKind kind, const SensorSample& sample) {
    SensorSample stored = sample;
    if (stored.sequence == 0) {
        stored.sequence = next_sequence_[kind_index(kind)]++;
    }
    if (stored.t_seconds == 0.0) {
        stored.t_seconds = clock_->now_seconds();
    }
    // The preset's kind is the argument's, not whatever the sample literal said: a caller who
    // presets `set_last_known(Geolocation, make_geo(...))` gets a geolocation sample back.
    stored.kind = kind;
    last_known_[kind_index(kind)] = stored;
}

void FakeSensorBackend::clear_last_known(SensorKind kind) noexcept {
    last_known_[kind_index(kind)].reset();
}

SensorSample FakeSensorBackend::push_sample(SensorSample sample) {
    const std::size_t index = kind_index(sample.kind);
    if (sample.sequence == 0) {
        sample.sequence = next_sequence_[index]++;
    } else if (sample.sequence >= next_sequence_[index]) {
        // Keep the fake's own numbering ahead of a caller-supplied one, so the next stamped
        // sample never repeats a sequence a test already saw.
        next_sequence_[index] = sample.sequence + 1;
    }
    if (sample.t_seconds == 0.0) {
        sample.t_seconds = clock_->now_seconds();
    }
    last_known_[index] = sample;
    pushed_.push_back(sample);

    Running& running = running_[index];
    if (running.active && running.sink != nullptr) {
        // Synchronous delivery on the test's stack: the documented deviation (header comment).
        // A correct sink copies and posts, which is correct on any thread.
        running.sink->on_sample(sample);
    } else {
        ++undelivered_[index];
    }
    return sample;
}

SensorSample FakeSensorBackend::push_geo(const GeoPosition& geo) {
    SensorSample sample = SensorSample::make_geo(0.0, geo);
    return push_sample(sample);
}

void FakeSensorBackend::fail_running(SensorKind kind, const SensorError& error) {
    const Running& running = running_[kind_index(kind)];
    if (!running.active || running.sink == nullptr) {
        return;
    }
    ++error_reports_;
    running.sink->on_error(kind, error);
}

std::size_t FakeSensorBackend::starts_for(SensorKind kind) const noexcept {
    std::size_t count = 0;
    for (const FakeSensorCall& call : calls_) {
        if (call.kind == kind && call.is_start) {
            ++count;
        }
    }
    return count;
}

std::size_t FakeSensorBackend::stops_for(SensorKind kind) const noexcept {
    std::size_t count = 0;
    for (const FakeSensorCall& call : calls_) {
        if (call.kind == kind && !call.is_start) {
            ++count;
        }
    }
    return count;
}

double FakeSensorBackend::granted_rate(SensorKind kind) const noexcept {
    const Running& running = running_[kind_index(kind)];
    return running.active ? running.granted_rate_hz : 0.0;
}

std::size_t FakeSensorBackend::undelivered(SensorKind kind) const noexcept {
    return undelivered_[kind_index(kind)];
}

std::string_view FakeSensorBackend::name() const noexcept {
    return "fake";
}

SensorBackendCapabilities FakeSensorBackend::capabilities() const {
    return capabilities_;
}

std::expected<double, SensorError>
FakeSensorBackend::start(SensorKind kind, double requested_rate_hz, SensorSink& sink) {
    // Record first: a refused start is still a call the module made, and the power rules are
    // proven by counting calls, not successes.
    calls_.push_back(FakeSensorCall{kind, requested_rate_hz, true});

    // A scripted failure fires before anything else, so a test can script `Unavailable` on a kind
    // that is otherwise perfectly supported.
    if (!start_failures_.empty()) {
        SensorError error = std::move(start_failures_.front());
        start_failures_.erase(start_failures_.begin());
        return std::unexpected(std::move(error));
    }
    if (!sensor_rate_valid(requested_rate_hz)) {
        return std::unexpected(make_error(SensorErrorKind::InvalidRate, "invalid-rate"));
    }
    const SensorCapability capability = capabilities_.capability(kind);
    if (!capability.supported) {
        return std::unexpected(make_error(SensorErrorKind::Unsupported, "unsupported"));
    }

    Running& running = running_[kind_index(kind)];
    if (running.active) {
        if (running.sink == &sink) {
            // Idempotent re-start with the same sink: the granted rate is unchanged (contract).
            return running.granted_rate_hz;
        }
        return std::unexpected(make_error(SensorErrorKind::Busy, "busy"));
    }

    // Negotiation is clamp-down only (spec section 6): ask for more than the cap and the granted
    // rate is the cap; an event-driven kind (cap 0) echoes the request.
    double granted = requested_rate_hz;
    if (capability.max_rate_hz > 0.0 && granted > capability.max_rate_hz) {
        granted = capability.max_rate_hz;
    }
    running.sink = &sink;
    running.granted_rate_hz = granted;
    running.active = true;
    return granted;
}

void FakeSensorBackend::stop(SensorKind kind) {
    calls_.push_back(FakeSensorCall{kind, 0.0, false});
    Running& running = running_[kind_index(kind)];
    running.active = false;
    running.sink = nullptr;
    running.granted_rate_hz = 0.0;
    // `last_known_` is deliberately retained: a fix from before the pause is still the last known
    // fix after it (seam contract on `last_known`).
}

bool FakeSensorBackend::is_running(SensorKind kind) const noexcept {
    return running_[kind_index(kind)].active;
}

std::optional<SensorSample> FakeSensorBackend::last_known(SensorKind kind) const {
    return last_known_[kind_index(kind)];
}

} // namespace tessera::appfw
