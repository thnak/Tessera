// SPDX-License-Identifier: MIT
//
// `SensorHub`: the app-facing sensor service over a `SensorBackend` (docs/specs/sensors-v1.md
// sections 8 and 9; slice 2). The seam (`sensor.hpp`) says what a sample is and the rules a back
// end keeps; this hub is the module half TSX and C++ components actually touch:
//
//   const sensors = useService<SensorHub>();
//   sensors.start("gyroscope", 50);                       // fire-and-forget, refusals in error()
//   const lat = useObservable(sensors.latitude);          // scalar cells (TSX manifest below)
//   // C++: auto sub = sensors.subscribe_stream(SensorKind::Gyroscope, &on_batch, ctx);
//
// **Modes.** Two reads sit over the per-kind ring, exactly as spec section 8 names them:
// `latest(kind)` is the newest sample as an `Observable<SensorSample>` (set once per drain, so N
// samples between two drains coalesce into one notification carrying the newest value), and
// `subscribe_stream` delivers each drain's batch, in arrival order, with producer sequences
// intact so a gap reads as ring drops. A drained ring holds nothing, so the hub also retains the
// newest sample per kind (`latest_value`) — that retained buffer, not `peek_latest` after a
// drain, is what `latest` is seeded from and what a `Suspended` pause keeps on screen.
//
// **Threading.** The hub's sink runs on the back end's thread: it copies the sample into the ring
// and posts one coalesced completion (a flag, not one post per sample). Every observable write,
// stream callback and back-end start/stop decision runs on the UI thread, in `drain` (via the
// completion, or via `pump()` in tests and headless runs). `on_error` follows the same route: copy
// the error, post, surface the result on the UI thread. Nothing here throws across threads.
//
// **Power (spec section 8).** A kind's back end starts on its first need — an explicit `start()`
// hold or a stream subscription — and stops when the last need goes away. `stop()` releases one
// explicit hold; a live stream subscription keeps the kind running, which the header of `stop()`
// states rather than hiding. `on_app_state(Suspended)` stops every running kind and retains the
// latest values; leaving `Suspended` restarts only kinds still needed, at their last requested
// rates.
//
// **Permission gate (spec section 8).** Geolocation is gated: when a `PermissionService` is
// injected, the hub refreshes it and starts `Geolocation` only on `Permission::Location` ==
// `Granted`; anything else is refused into `state()`/`error()` without a back-end call. A null
// permission service is the explicit "this platform needs no location permission" composition
// (the desktop rows of permissions-v1.md section 3) — the hub never silently assumes a grant it
// was configured to check.
//
// **TSX surface.** `Observable<SensorSample>` cannot bind in TSX, so the builtin manifest
// registers scalar cells only: the geolocation fields as `float` observables (absent optional
// fields read as `NaN`), `has_fix`, `error`, `dropped_total` and the keyed `state(kind)` string,
// plus `start(kind, rate)`, `stop(kind)` and `request_fix()`. Motion streams stay C++-only in
// this slice (the gyroscope stream included); see sensors-v1.md section 8.
//
// `SensorBackendHub` is the default implementation over a `SensorBackend`, a `CompletionQueue` and
// the window's `UpdateScheduler`, all borrowed and all required to outlive it.
#pragma once

#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/sensor.hpp"
#include "tessera/appfw/service_id.hpp"
#include "tessera/runtime/async.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace tessera::ui {
class UpdateScheduler;
}

namespace tessera::appfw {

class PermissionService;
enum class AppState : std::uint8_t;

namespace detail {
class SensorHubImpl;
} // namespace detail

// How the hub sizes its per-kind rings and what rate a kind with no explicit `start()` runs at.
// `ring_capacity` is per kind; a frame drains at most that many samples per kind.
struct SensorHubConfig {
    double default_rate_hz = 50.0;    // motion kinds with no explicit rate
    double geolocation_rate_hz = 1.0; // fixes are events, not a firehose (spec section 6)
    std::size_t ring_capacity = 256;
};

class SensorHub {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.sensors");

    // One drain's samples, oldest first, valid only for the call (the caller copies what it
    // keeps). Called on the UI thread from the drain; `context` is the subscriber's own pointer.
    // Unsubscribing from inside a callback is safe and takes effect for the rest of the batch.
    using StreamCallback = void (*)(void* context, std::span<const SensorSample> batch);

    // RAII handle on one stream subscription. Destroying it (or `unsubscribe()`) releases the
    // subscription and stops the kind when it was the last need. Keeps the hub implementation
    // alive, so releasing after the hub is destroyed is a safe no-op.
    class StreamSubscription {
    public:
        StreamSubscription() noexcept = default;
        StreamSubscription(const StreamSubscription&) = delete;
        StreamSubscription& operator=(const StreamSubscription&) = delete;

        StreamSubscription(StreamSubscription&& other) noexcept
            : impl_(std::move(other.impl_)),
              kind_(other.kind_),
              id_(other.id_) {
            other.id_ = 0;
        }

        StreamSubscription& operator=(StreamSubscription&& other) noexcept {
            if (this != &other) {
                unsubscribe();
                impl_ = std::move(other.impl_);
                kind_ = other.kind_;
                id_ = other.id_;
                other.id_ = 0;
            }
            return *this;
        }

        ~StreamSubscription() {
            unsubscribe();
        }

        // Idempotent, and safe from inside a stream callback (including this subscription's own).
        void unsubscribe() noexcept;

        [[nodiscard]] bool active() const noexcept {
            return id_ != 0;
        }

    private:
        friend class SensorBackendHub;
        friend class detail::SensorHubImpl;

        // Built by the impl's `subscribe_stream` (and forwarded by `SensorBackendHub`); kept out
        // of the public surface, so a subscription can only come from subscribing.
        StreamSubscription(std::shared_ptr<detail::SensorHubImpl> impl, SensorKind kind,
                           std::uint64_t id) noexcept
            : impl_(std::move(impl)),
              kind_(kind),
              id_(id) {}

        std::shared_ptr<detail::SensorHubImpl> impl_;
        SensorKind kind_ = SensorKind::Accelerometer;
        std::uint64_t id_ = 0;
    };

    virtual ~SensorHub() = default;

    // --- control (fire-and-forget: refusals land in `error()`/`state()`, never thrown) ----------

    // Takes one explicit hold on `kind` at `rate_hz` (clamped by the back end; the granted rate
    // is `granted_rate(kind)`) and starts the back end if this is the first need. An invalid rate
    // is refused into `error()` with no hold taken and no back-end call. Principal form for C++;
    // TSX calls the `(string_view, double)` overload below.
    virtual void start(SensorKind kind, double rate_hz) = 0;
    // The TSX spelling: parses `kind` with `sensor_from_name`; an unknown name is
    // `error() == "unknown-kind"` and nothing else happens.
    virtual void start(std::string_view kind, double rate_hz) = 0;
    // Releases one explicit hold. A kind with a live stream subscription (or a pending one-shot
    // fix) keeps running — `stop()` releases its own holds, it does not cancel consumers.
    virtual void stop(SensorKind kind) = 0;
    virtual void stop(std::string_view kind) = 0;

    // Geolocation one-shot: seeds the latest cells from the back end's `last_known` at once, then
    // starts the back end just long enough to deliver one fresh fix and stops again (unless a
    // real subscriber keeps it running). Permission-gated exactly like `start(Geolocation, ...)`.
    virtual void request_fix() = 0;
    // Alias of `request_fix()` for call sites that read better as a refresh.
    virtual void refresh() = 0;

    // Feeds the app lifecycle state (lifecycle.hpp). `Suspended` pauses every running kind
    // (latest values retained); leaving it restarts only kinds still needed. `Terminating` /
    // `Terminated` stop everything and never resume.
    virtual void on_app_state(AppState state) = 0;

    // Drains every kind's ring on the UI thread now. The completion posted by the sink calls the
    // per-kind drain; `pump()` is the explicit form tests and headless hosts use instead of (or
    // in addition to) draining the completion queue. Idempotent: an empty ring notifies nobody.
    virtual void pump() = 0;

    // --- latest-value observables (one per kind, created at construction) ------------------------

    // The newest sample of `kind` (spec section 8 `latest`). Empty-valued (sequence 0) until the
    // first sample or a `last_known` seed.
    [[nodiscard]] virtual Observable<SensorSample>& latest(SensorKind kind) noexcept = 0;
    // The geolocation payload of the newest fix (`latest(Geolocation).geo`, as its own cell).
    [[nodiscard]] virtual Observable<GeoPosition>& geolocation() noexcept = 0;
    // The retained newest sample, or `nullopt` before the first one. The read a component uses
    // outside an observable subscription, and the value a `Suspended` pause keeps.
    [[nodiscard]] virtual std::optional<SensorSample> latest_value(SensorKind kind) const = 0;

    // --- geolocation scalars (the TSX-readable cells; absent optionals read as NaN) --------------

    [[nodiscard]] virtual Observable<double>& latitude() noexcept = 0;
    [[nodiscard]] virtual Observable<double>& longitude() noexcept = 0;
    [[nodiscard]] virtual Observable<double>& altitude() noexcept = 0;
    [[nodiscard]] virtual Observable<double>& accuracy() noexcept = 0;
    [[nodiscard]] virtual Observable<double>& heading() noexcept = 0;
    [[nodiscard]] virtual Observable<double>& speed() noexcept = 0;
    // True once any fix (live or `last_known`) has been applied.
    [[nodiscard]] virtual Observable<bool>& has_fix() noexcept = 0;

    // --- stream mode
    // ------------------------------------------------------------------------------

    // Subscribes to `kind`'s batches. The first subscription is a need: it starts the back end
    // (at the last requested rate, or the config default) unless already running. The returned
    // subscription releases the need when it dies.
    [[nodiscard]] virtual StreamSubscription
    subscribe_stream(SensorKind kind, StreamCallback callback, void* context) = 0;

    // --- status cells
    // -------------------------------------------------------------------------------

    // Per-kind lifecycle word: "idle" | "running" | "paused" | "error" | "unsupported" |
    // "permission-denied". The TSX keyed form is the `(string_view)` overload.
    [[nodiscard]] virtual Observable<std::string>& state(SensorKind kind) noexcept = 0;
    [[nodiscard]] virtual Observable<std::string>& state(std::string_view kind) noexcept = 0;
    // The last refusal as `"<kind>:<token>"` (e.g. `"geolocation:permission-denied"`), cleared by
    // the next accepted start. Never carries a coordinate (the spec section 4 privacy rule).
    [[nodiscard]] virtual Observable<std::string>& error() noexcept = 0;
    // Samples overwritten in `kind`'s ring because nobody drained in time (monotonic).
    [[nodiscard]] virtual Observable<std::uint64_t>& dropped(SensorKind kind) noexcept = 0;
    // Samples delivered to the UI thread (drained) for `kind`, drops excluded.
    [[nodiscard]] virtual Observable<std::uint64_t>& accepted(SensorKind kind) noexcept = 0;
    // `dropped` summed over kinds, as the `int` the TSX manifest registers (saturates).
    [[nodiscard]] virtual Observable<int>& dropped_total() noexcept = 0;

    // --- queries
    // ------------------------------------------------------------------------------------

    [[nodiscard]] virtual bool is_running(SensorKind kind) const noexcept = 0;
    // The rate the back end granted for the running kind; 0 when not running.
    [[nodiscard]] virtual double granted_rate(SensorKind kind) const noexcept = 0;
    // From the cached capability table (refreshed at construction, by `refresh_capabilities()`,
    // and on lifecycle/permission transitions — never per sample, spec section 9).
    [[nodiscard]] virtual bool supports(SensorKind kind) const noexcept = 0;
    [[nodiscard]] virtual SensorBackendCapabilities capabilities() const = 0;
    virtual void refresh_capabilities() = 0;
};

class SensorBackendHub final : public SensorHub {
public:
    // `backend`, `completions` and `scheduler` are borrowed and must outlive the hub.
    // `permissions` is borrowed too and nullable (see the header comment's gate rule).
    SensorBackendHub(SensorBackend& backend, runtime::CompletionQueue& completions,
                     ui::UpdateScheduler& scheduler, SensorHubConfig config = {},
                     PermissionService* permissions = nullptr);
    ~SensorBackendHub() override;

    SensorBackendHub(const SensorBackendHub&) = delete;
    SensorBackendHub& operator=(const SensorBackendHub&) = delete;

    void start(SensorKind kind, double rate_hz) override;
    void start(std::string_view kind, double rate_hz) override;
    void stop(SensorKind kind) override;
    void stop(std::string_view kind) override;
    void request_fix() override;
    void refresh() override;
    void on_app_state(AppState state) override;
    void pump() override;

    [[nodiscard]] Observable<SensorSample>& latest(SensorKind kind) noexcept override;
    [[nodiscard]] Observable<GeoPosition>& geolocation() noexcept override;
    [[nodiscard]] std::optional<SensorSample> latest_value(SensorKind kind) const override;

    [[nodiscard]] Observable<double>& latitude() noexcept override;
    [[nodiscard]] Observable<double>& longitude() noexcept override;
    [[nodiscard]] Observable<double>& altitude() noexcept override;
    [[nodiscard]] Observable<double>& accuracy() noexcept override;
    [[nodiscard]] Observable<double>& heading() noexcept override;
    [[nodiscard]] Observable<double>& speed() noexcept override;
    [[nodiscard]] Observable<bool>& has_fix() noexcept override;

    [[nodiscard]] StreamSubscription subscribe_stream(SensorKind kind, StreamCallback callback,
                                                      void* context) override;

    [[nodiscard]] Observable<std::string>& state(SensorKind kind) noexcept override;
    [[nodiscard]] Observable<std::string>& state(std::string_view kind) noexcept override;
    [[nodiscard]] Observable<std::string>& error() noexcept override;
    [[nodiscard]] Observable<std::uint64_t>& dropped(SensorKind kind) noexcept override;
    [[nodiscard]] Observable<std::uint64_t>& accepted(SensorKind kind) noexcept override;
    [[nodiscard]] Observable<int>& dropped_total() noexcept override;

    [[nodiscard]] bool is_running(SensorKind kind) const noexcept override;
    [[nodiscard]] double granted_rate(SensorKind kind) const noexcept override;
    [[nodiscard]] bool supports(SensorKind kind) const noexcept override;
    [[nodiscard]] SensorBackendCapabilities capabilities() const override;
    void refresh_capabilities() override;

private:
    std::shared_ptr<detail::SensorHubImpl> impl_;
};

} // namespace tessera::appfw
