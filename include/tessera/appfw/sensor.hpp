// SPDX-License-Identifier: MIT
//
// The sensor seam and its value types (docs/specs/sensors-v1.md sections 3-6). This header is the
// *whole* platform boundary for motion and position sensors, exactly as `permission.hpp` is for
// permissions and `shell_backend.hpp` for the shell: a back end turns a `SensorKind` and a
// requested rate into samples, and names no platform type to do it.
//
// **What the seam owns, and what the module owns.** The split is what lets one contract suite pin
// behaviour once instead of per platform:
//
// | Rule (spec section) | Owner | Why |
// |---|---|---|
// | 3, the closed `SensorKind` set and the units of each sample | **module** | one vocabulary, or
// five platforms disagree about what "acceleration" means |
// | 4, copy-in value samples (`SensorSample`, `GeoPosition`) | **module** | bridges copy values in
// (ADR-024); a borrowed platform object never crosses |
// | 5, the threading rule below | **back end + module** | only the back end knows its thread; only
// the module knows the UI thread |
// | 6, rate negotiation (`InvalidRate`, clamp-down, `Busy`) | **module policy, back end reports** |
// the request is the module's to validate; what the hardware can do is the back end's to report |
// | 8, start on first subscriber, stop on last, `Suspended` pause | **module** | power policy is
// the app's, not the OS's |
// | 9, capability honesty | **back end reports, module caches** | the platform is the only thing
// that knows what it has |
//
// **The contract every back end keeps** (ADR-024: no per-sample FFI, errors as values, callbacks
// marshal to the UI thread):
//
//   1. `start()` returns at once. It never blocks the caller and never delivers a sample on the
//      caller's stack; samples arrive through the sink, on the back end's own thread.
//   2. The sink is called on the back end's thread with a `const SensorSample&` that is valid
//      only for that call. The sink copies what it needs synchronously (the module copies into
//      its ring and posts to the `CompletionQueue`); the back end must not touch the sample after
//      the call returns, and must never call UI code directly.
//   3. Errors are values: `start()` reports failure as `std::unexpected(SensorError)`, never by
//      throwing across the seam. A failure that develops while running (device removed) is
//      reported through `SensorSink::on_error`.
//   4. It reports what the platform resolved, not what was asked: the granted rate may be lower
//      than the requested one (section 6), and `last_known` is the last delivered sample, never a
//      fabricated one.
//   5. `stop()` is idempotent and, once it returns, no further `on_sample` call for that kind is
//      in flight on any thread the back end owns. A sample already being delivered when `stop()`
//      was called may complete that one call; it must not start another.
//   6. `capabilities()` and `last_known()` are cheap, side-effect-free queries the module calls at
//      start and on a permission/lifecycle change, never per sample.
//
// `FakeSensorBackend` (`sensor_fake.hpp`) is the in-tree implementation the contract suite and a
// headless run use; it is deterministic and single-threaded by design.
#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::appfw {

// Spec section 3's closed set. A kind outside it does not exist, which keeps back ends from
// inventing platform-specific sample shapes. The enumerator values are indices into the fixed
// per-kind capability table, so adding a kind is an append and never a renumbering.
enum class SensorKind : std::uint8_t {
    // Proper acceleration minus gravity cancelled on most platforms; m/s^2 per axis. Whether
    // gravity is included is the back end's platform mapping to document (spec section 3).
    Accelerometer = 0,
    // Angular velocity around each device axis; rad/s per axis.
    Gyroscope,
    // Ambient magnetic field along each device axis; microtesla per axis.
    Magnetometer,
    // Device attitude as (yaw, pitch, roll) in degrees; see spec section 3 for why the seam
    // carries this shape and not a quaternion.
    Orientation,
    // A geographic fix; the payload is `GeoPosition`, not `vec3` (spec section 4).
    Geolocation,
};

inline constexpr std::size_t kSensorCount = 5;

// Spec section 4's copy-in fix. Latitude/longitude are degrees (WGS 84), altitude is metres
// above the WGS 84 ellipsoid, accuracy is metres, heading is degrees clockwise from true north
// and speed is metres per second. The three measurements a platform may not have are
// `std::optional`, so "no heading because the device is stationary" is representable instead of
// being smuggled as a sentinel the next reader has to remember. `accuracy_m` is the one exception:
// 0 means "not reported", because every platform reports something there and an optional around
// a near-universal field would make the common case read like an absence.
struct GeoPosition {
    double latitude_deg = 0.0;
    double longitude_deg = 0.0;
    std::optional<double> altitude_m;
    double accuracy_m = 0.0;
    std::optional<double> heading_deg;
    std::optional<double> speed_mps;

    [[nodiscard]] friend bool operator==(const GeoPosition&, const GeoPosition&) = default;
};

// One delivered measurement. `kind` says which payload is live: for the four motion kinds it is
// `vec3` (SI units per section 3, zero for axes a platform does not fill); for `Geolocation` it
// is `geo` and `vec3` is all zeros. Both fields are always present rather than a variant, so a
// sample is trivially copyable across the seam, equality-comparable (which `Observable<T>`
// requires), and has no inactive-member UB to reason about; the size cost is paid once per
// sample in the ring, not per frame.
//
// `t_seconds` is on the injected monotonic clock the module hands the back end, never a wall
// clock, so a test replaying a script sees the times it scripted. `sequence` is per-kind,
// assigned by the producer (the hub for real back ends, the fake for tests), starts at 1 and only
// increases; 0 is never a delivered sequence.
struct SensorSample {
    SensorKind kind = SensorKind::Accelerometer;
    double t_seconds = 0.0;
    std::uint64_t sequence = 0;
    std::array<float, 3> vec3{};
    GeoPosition geo{};

    // The two shapes a producer builds. Everything else is a struct literal in a test.
    [[nodiscard]] static SensorSample make_vec3(SensorKind kind_in, double t_seconds_in, float x,
                                                float y, float z) {
        SensorSample sample;
        sample.kind = kind_in;
        sample.t_seconds = t_seconds_in;
        sample.vec3 = {x, y, z};
        return sample;
    }
    [[nodiscard]] static SensorSample make_geo(double t_seconds_in, const GeoPosition& geo_in) {
        SensorSample sample;
        sample.kind = SensorKind::Geolocation;
        sample.t_seconds = t_seconds_in;
        sample.geo = geo_in;
        return sample;
    }

    [[nodiscard]] friend bool operator==(const SensorSample&, const SensorSample&) = default;
};

[[nodiscard]] constexpr std::string_view sensor_name(SensorKind kind) noexcept {
    switch (kind) {
    case SensorKind::Accelerometer:
        return "accelerometer";
    case SensorKind::Gyroscope:
        return "gyroscope";
    case SensorKind::Magnetometer:
        return "magnetometer";
    case SensorKind::Orientation:
        return "orientation";
    case SensorKind::Geolocation:
        return "geolocation";
    }
    return "unknown";
}

// The inverse, for the project-config parser. False for a name outside the set, which is the
// config error the spec requires naming.
[[nodiscard]] constexpr bool sensor_from_name(std::string_view name, SensorKind& out) noexcept {
    constexpr SensorKind kAll[] = {SensorKind::Accelerometer, SensorKind::Gyroscope,
                                   SensorKind::Magnetometer, SensorKind::Orientation,
                                   SensorKind::Geolocation};
    for (const SensorKind kind : kAll) {
        if (sensor_name(kind) == name) {
            out = kind;
            return true;
        }
    }
    return false;
}

// True for the one kind whose payload is `GeoPosition` rather than `vec3`.
[[nodiscard]] constexpr bool sensor_is_geolocation(SensorKind kind) noexcept {
    return kind == SensorKind::Geolocation;
}

// The bit a kind occupies in a capability mask.
[[nodiscard]] constexpr std::uint64_t sensor_mask(SensorKind kind) noexcept {
    return std::uint64_t{1} << static_cast<std::uint8_t>(kind);
}

// Every kind in the set, which is what a test that is not about the table wants.
[[nodiscard]] constexpr std::uint64_t all_sensors_mask() noexcept {
    return (std::uint64_t{1} << kSensorCount) - 1;
}

// Spec section 6's error vocabulary. Using a sensor the platform does not have is a capability
// fact (`Unsupported`, reported by `capabilities()`), and refusing to start one is an error value;
// the two are kept distinct so a UI can say "this device has no gyroscope" without treating it as
// a failure. A permission refusal is `PermissionDenied` here and a `PermissionState` in the
// permission module: the module normally asks the permission service first (spec section 9), and
// this kind exists for back ends that check inline.
enum class SensorErrorKind : std::uint8_t {
    // This build or platform has no such sensor.
    Unsupported = 0,
    // The sensor exists but is not usable right now (powered off, claimed by another app).
    Unavailable,
    // The matching permission (`Permission::Location` for geolocation) is not granted.
    PermissionDenied,
    // The requested rate is not a usable number (not positive and finite). Asking for more than
    // the maximum is *not* this: it clamps (spec section 6).
    InvalidRate,
    // The kind is already running with a different sink.
    Busy,
    // The platform call itself failed. `detail` is a stable, non-localised token.
    Platform,
};

[[nodiscard]] constexpr std::string_view sensor_error_kind_name(SensorErrorKind kind) noexcept {
    switch (kind) {
    case SensorErrorKind::Unsupported:
        return "unsupported";
    case SensorErrorKind::Unavailable:
        return "unavailable";
    case SensorErrorKind::PermissionDenied:
        return "permission-denied";
    case SensorErrorKind::InvalidRate:
        return "invalid-rate";
    case SensorErrorKind::Busy:
        return "busy";
    case SensorErrorKind::Platform:
        return "platform";
    }
    return "unknown";
}

struct SensorError {
    SensorErrorKind kind = SensorErrorKind::Platform;
    // Short, stable, non-localised. It never carries a coordinate, a path or user data (the
    // diagnostics privacy rule): a position is the most sensitive value this seam moves, and it
    // must not leak into a log line through an error string.
    std::string detail;

    [[nodiscard]] friend bool operator==(const SensorError&, const SensorError&) = default;
};

// What one kind can do on this platform. `max_rate_hz == 0` with `supported == true` means the
// kind is event-driven and has no meaningful rate cap (a geolocation push, a significant-motion
// event); a requested rate is then echoed back as granted. `min_rate_hz` is advisory for the UI
// ("below this the platform will batch or refuse"); the module does not enforce it in this slice.
struct SensorCapability {
    bool supported = false;
    double max_rate_hz = 0.0;
    double min_rate_hz = 0.0;

    [[nodiscard]] friend bool operator==(const SensorCapability&,
                                         const SensorCapability&) = default;
};

// What a back end reports about the whole set. `per_kind` is indexed by the `SensorKind`
// enumerator value, which is why the enumerators are an append-only list.
struct SensorBackendCapabilities {
    std::array<SensorCapability, kSensorCount> per_kind{};

    [[nodiscard]] SensorCapability capability(SensorKind kind) const noexcept {
        return per_kind[static_cast<std::size_t>(static_cast<std::uint8_t>(kind))];
    }
    [[nodiscard]] bool supports(SensorKind kind) const noexcept {
        return capability(kind).supported;
    }
    [[nodiscard]] double max_rate_hz(SensorKind kind) const noexcept {
        return capability(kind).max_rate_hz;
    }

    [[nodiscard]] friend bool operator==(const SensorBackendCapabilities&,
                                         const SensorBackendCapabilities&) = default;
};

// The receiver a back end delivers to. It is the module's sink (in this slice: a test's recording
// sink; in the next: the hub, which copies the sample into its ring on the back end's thread and
// posts the wake to the `CompletionQueue`). It is deliberately not a `std::function`: the call
// rate is the one hot path this seam has, and it must not type-erase or allocate per sample.
class SensorSink {
public:
    SensorSink() = default;
    SensorSink(const SensorSink&) = delete;
    SensorSink& operator=(const SensorSink&) = delete;
    virtual ~SensorSink() = default;

    // One sample, by const reference, valid only until this call returns (contract 2). Called on
    // the back end's thread, never the UI thread.
    virtual void on_sample(const SensorSample& sample) = 0;

    // A failure that developed while running. The default ignores it, so a sink that only ever
    // wants samples needs no code; the module overrides it to surface the error on the UI thread.
    virtual void on_error(SensorKind kind, const SensorError& error) {
        (void)kind;
        (void)error;
    }
};

// The platform half. One implementation per platform; `FakeSensorBackend` (`sensor_fake.hpp`) is
// the in-tree one the contract suite and an app's own test run against.
class SensorBackend {
public:
    SensorBackend() = default;
    SensorBackend(const SensorBackend&) = delete;
    SensorBackend& operator=(const SensorBackend&) = delete;
    virtual ~SensorBackend() = default;

    // A short, stable name for diagnostics ("fake", "android"). Never a platform type and never
    // localised.
    [[nodiscard]] virtual std::string_view name() const noexcept = 0;

    // What this platform supports and at what rates. Cached by the module at start and refreshed
    // on a permission/lifecycle change, never per sample (contract 6).
    [[nodiscard]] virtual SensorBackendCapabilities capabilities() const = 0;

    // Starts delivering `kind` to `sink` at (approximately) `requested_rate_hz`. On success the
    // value is the *granted* rate after negotiation (spec section 6): clamped down to the
    // platform maximum, or the request echoed for an event-driven kind. On failure the error
    // says which refusal it was, and no sample will arrive for this call. Starting a kind that
    // is already running with the same sink is an idempotent success returning the current
    // granted rate; with a different sink it is `Busy`.
    [[nodiscard]] virtual std::expected<double, SensorError>
    start(SensorKind kind, double requested_rate_hz, SensorSink& sink) = 0;

    // Stops `kind`. Idempotent, and after it returns no new `on_sample` call for the kind starts
    // (contract 5). Stopping a kind that was never started is a no-op, not an error.
    virtual void stop(SensorKind kind) = 0;

    // Whether `kind` is currently delivering. The module's lifecycle policy (section 8) branches
    // on this rather than on its own bookkeeping, so the two cannot drift apart.
    [[nodiscard]] virtual bool is_running(SensorKind kind) const noexcept = 0;

    // The most recent sample this back end delivered for `kind`, or `std::nullopt` if it has
    // delivered none since construction. Retained across `stop()`: a fix obtained before a pause
    // is still the last known fix after it (spec section 8). Never fabricates a sample.
    [[nodiscard]] virtual std::optional<SensorSample> last_known(SensorKind kind) const = 0;
};

// The one rate-validity rule both the module and every back end share (spec section 6): a rate is
// a positive finite number. Centralised so a back end cannot accept `NaN` where the module
// refused it.
[[nodiscard]] inline bool sensor_rate_valid(double requested_rate_hz) noexcept {
    return requested_rate_hz > 0.0 && std::isfinite(requested_rate_hz);
}

} // namespace tessera::appfw
