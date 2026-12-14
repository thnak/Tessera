// SPDX-License-Identifier: MIT
//
// `FakeSensorBackend`: the deterministic in-tree back end (docs/specs/sensors-v1.md section 10).
// It ships in the library rather than in `tests/unit` for the reason `FakePermissionBackend` and
// `FakeShell` do: it fakes the module's *seam*, so an app's own test, a headless run and the
// contract suite share one definition of "what the sensor delivered".
//
// **Determinism, stated precisely.** There is no thread and no wall clock in this file. The test
// is the producer: it calls `push_sample`, the fake stamps the sample with the injected `Clock`
// and a per-kind sequence, and delivers it to the started sink synchronously, on the test's own
// call stack. That is the one deliberate deviation from seam contract 2 (real back ends deliver
// on their own thread); it is invisible to a correct consumer, because a correct sink only
// copies and posts, which is thread-agnostic, and it buys exact ordering - a sample pushed is a
// sample in the sink before `push_sample` returns. `push_sample` on a kind that is not running
// still records the sample as that kind's `last_known` and counts it in `undelivered`, so a test
// that pushes before `start` sees the mistake as data instead of silence.
//
// **What it reproduces.** Every fact a test needs is reachable with data alone:
//
//   * a supported kind at a rate cap (`set_capability`), or none (`set_supported(false)`), which
//     is the `Unsupported` refusal;
//   * a start that fails for each documented reason (`fail_next_start`);
//   * a rate request above the cap, which clamps and reports the granted rate;
//   * scripted samples of either payload shape (`push_sample`, `push_geo`), stamped from the
//     `ManualClock` the test advances;
//   * a `last_known` preset (`set_last_known`) for the "show the previous fix at mount" case;
//   * a mid-stream failure (`fail_running`), delivered through `SensorSink::on_error`.
//
// Every `start`/`stop` call is recorded in `calls()`, in order, so a test asserts that the module
// *did not start* a sensor it had no subscriber for - which is how the power rules of section 8
// are proven rather than assumed.
#pragma once

#include "tessera/appfw/sensor.hpp"
#include "tessera/runtime/clock.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// One recorded lifecycle call. The state a test asks about is "did the module start the hardware,
// and for what rate", and a counter alone cannot answer the second half.
struct FakeSensorCall {
    SensorKind kind = SensorKind::Accelerometer;
    double rate_hz = 0.0; // the requested rate for a start, 0 for a stop
    bool is_start = true;

    [[nodiscard]] friend bool operator==(const FakeSensorCall&, const FakeSensorCall&) = default;
};

class FakeSensorBackend final : public SensorBackend {
public:
    // The clock is what a pushed sample is stamped with. Borrowed and must outlive the fake.
    explicit FakeSensorBackend(runtime::Clock& clock);

    FakeSensorBackend(const FakeSensorBackend&) = delete;
    FakeSensorBackend& operator=(const FakeSensorBackend&) = delete;

    // --- scripting ---------------------------------------------------------------------------

    // The whole capability table at once, for a test that models one platform in one line; or one
    // kind at a time (the common case - almost every test cares about exactly one kind).
    void set_capabilities(SensorBackendCapabilities capabilities) noexcept;
    void set_capability(SensorKind kind, SensorCapability capability) noexcept;
    void set_supported(SensorKind kind, bool supported) noexcept;
    // The rate cap `start` clamps to; 0 means event-driven (no cap, the request echoes back).
    void set_max_rate(SensorKind kind, double max_rate_hz) noexcept;

    // The next `n` start calls fail with `error` (after the call is recorded). This is how an
    // `Unavailable`, `PermissionDenied` or `Busy` refusal is scripted without a platform.
    void fail_next_start(const SensorError& error, std::size_t n = 1);

    // A `last_known` preset: what the back end reports before anything was pushed. The stamp is
    // the clock's current time unless the caller already stamped the sample.
    void set_last_known(SensorKind kind, const SensorSample& sample);
    void clear_last_known(SensorKind kind) noexcept;

    // --- driving -----------------------------------------------------------------------------

    // Stamps `sample` (sequence assigned per kind if it is 0; `t_seconds` taken from the clock
    // when it is 0), records it as the kind's last known, and - if the kind is running - delivers
    // it to the sink before returning. Returns the delivered/stamped sample. The test is the
    // producer thread; see the header comment for why that is sound.
    SensorSample push_sample(SensorSample sample);

    // The geolocation convenience: builds the fix, stamps it, pushes it.
    SensorSample push_geo(const GeoPosition& geo);

    // Reports a mid-stream failure to the running sink's `on_error`, exactly as a device removal
    // would. A no-op when the kind is not running (there is no sink to tell), which a test can
    // assert via `error_reports()`.
    void fail_running(SensorKind kind, const SensorError& error);

    // --- observation -------------------------------------------------------------------------

    [[nodiscard]] const std::vector<FakeSensorCall>& calls() const noexcept {
        return calls_;
    }
    // How many times `start` was called for this kind (successful or not) - the power rules are
    // proven by this being 0, or by a matching stop.
    [[nodiscard]] std::size_t starts_for(SensorKind kind) const noexcept;
    [[nodiscard]] std::size_t stops_for(SensorKind kind) const noexcept;
    // The granted rate of the currently running kind; 0 when not running.
    [[nodiscard]] double granted_rate(SensorKind kind) const noexcept;
    // Samples pushed while the kind was not running: recorded as last known, never delivered.
    [[nodiscard]] std::size_t undelivered(SensorKind kind) const noexcept;
    [[nodiscard]] std::size_t error_reports() const noexcept {
        return error_reports_;
    }
    // Every sample the fake stamped, in push order, delivered or not. The "what did the test
    // feed it" record a failure message can quote.
    [[nodiscard]] const std::vector<SensorSample>& pushed() const noexcept {
        return pushed_;
    }

    // `SensorBackend`.
    [[nodiscard]] std::string_view name() const noexcept override;
    [[nodiscard]] SensorBackendCapabilities capabilities() const override;
    [[nodiscard]] std::expected<double, SensorError>
    start(SensorKind kind, double requested_rate_hz, SensorSink& sink) override;
    void stop(SensorKind kind) override;
    [[nodiscard]] bool is_running(SensorKind kind) const noexcept override;
    [[nodiscard]] std::optional<SensorSample> last_known(SensorKind kind) const override;

private:
    struct Running {
        SensorSink* sink = nullptr;
        double granted_rate_hz = 0.0;
        bool active = false;
    };

    static std::size_t kind_index(SensorKind kind) noexcept {
        return static_cast<std::size_t>(static_cast<std::uint8_t>(kind));
    }

    runtime::Clock* clock_ = nullptr;
    SensorBackendCapabilities capabilities_;
    std::array<Running, kSensorCount> running_{};
    std::array<std::optional<SensorSample>, kSensorCount> last_known_{};
    std::array<std::uint64_t, kSensorCount> next_sequence_{};
    std::array<std::size_t, kSensorCount> undelivered_{};
    std::vector<FakeSensorCall> calls_;
    std::vector<SensorSample> pushed_;
    std::vector<SensorError> start_failures_;
    std::size_t error_reports_ = 0;
};

} // namespace tessera::appfw
