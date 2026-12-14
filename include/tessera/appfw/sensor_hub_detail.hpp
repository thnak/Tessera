// SPDX-License-Identifier: MIT
//
// The shared implementation behind `SensorHub` (sensor_hub.hpp). It lives in its own header so the
// sink, the stream subscriptions and the completion closures can all name it without the hub
// header growing a second primary type per file's budget — and so the one rule that matters is
// stated where every writer sees it:
//
// **State lives here, in a `shared_ptr` the sink's completions and the stream subscriptions keep
// alive.** `SensorBackendHub` owns one reference; a stream callback posting through the
// `CompletionQueue` and a `StreamSubscription` outliving the hub both hold another (`weak_ptr`
// upgrade in `release_slot`, a plain reference everywhere else). Destroying the hub therefore
// cannot dangle a queued wake — the same shape `PermissionService`'s impl uses for in-flight
// prompts.
//
// **Thread partition, stated as ownership:**
//
//   * Producer (back-end thread, via `HubSink`): copies each sample into the kind's ring, retains
//     the newest sample, and posts at most one coalesced completion per burst. The running/posted
//     flags it sets are atomics; it touches nothing else.
//   * UI thread: everything else — observable `set()`s, stream callbacks, back-end start/stop,
//     permission reads, lifecycle transitions. `drain_kind` is the only function that moves ring
//     samples into observables, and it runs there only.
//
// The per-kind slots are fixed at construction (five rings, five latest cells, five stream
// registries): subscribing allocates (mount work, like `Observable::subscribe`), draining and
// `set()` allocate nothing.
#pragma once

#include "tessera/appfw/lifecycle.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/permission.hpp"
#include "tessera/appfw/sensor.hpp"
#include "tessera/appfw/sensor_hub.hpp"
#include "tessera/appfw/sensor_ring.hpp"
#include "tessera/runtime/async.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tessera::appfw {

class PermissionService;

namespace detail {

inline constexpr std::size_t kSensorHubRingCapacity = 256;

// The one error token a refusal lands in the hub-global `error()` cell: `"<kind>:<token>"`.
// Never a coordinate, path or user text (sensors-v1.md section 4's privacy rule) — `detail` from
// a back end is a stable token by contract, and this is the one place it is copied.
[[nodiscard]] inline std::string sensor_hub_error_token(SensorKind kind, std::string_view token) {
    std::string text(sensor_name(kind));
    text += ':';
    text += token;
    return text;
}

// One stream subscriber. Plain data behind a test-visible id; the registry is per kind and small
// (a chart, a recogniser), so a linear scan is the honest structure and unsubscribing mid-batch
// nulls the slot instead of shifting (the `Observable` pass rule).
struct SensorStreamSlot {
    std::uint64_t id = 0;
    SensorHub::StreamCallback callback = nullptr;
    void* context = nullptr;
};

class SensorHubImpl final : public std::enable_shared_from_this<SensorHubImpl> {
public:
    struct KindState {
        KindState(ui::UpdateScheduler& scheduler, std::size_t ring_capacity)
            : ring(ring_capacity),
              latest_cell(scheduler, SensorSample{}),
              state_cell(scheduler, std::string{"idle"}),
              dropped_cell(scheduler, std::uint64_t{0}),
              accepted_cell(scheduler, std::uint64_t{0}) {}

        SensorSampleRing ring;
        Observable<SensorSample> latest_cell;
        Observable<std::string> state_cell;
        Observable<std::uint64_t> dropped_cell;
        Observable<std::uint64_t> accepted_cell;

        // Retained newest sample, written by the producer (sink) side so a drain that consumed
        // the ring still has a latest to publish (spec section 8). Read on the UI thread in
        // `drain_kind`.
        SensorSample retained{};
        bool has_retained = false;

        // Producer-side flags (atomics: the sink sets them off-thread).
        std::atomic<bool> running{false};
        std::atomic<bool> drain_posted{false};

        // UI-thread bookkeeping.
        std::size_t explicit_holds = 0; // `start()` holds not yet released by `stop()`
        std::size_t stream_count = 0;   // live stream subscriptions
        bool fix_pending = false;       // a one-shot `request_fix()` is in flight
        bool error_reported = false;    // `on_error` latched until the next accepted start
        double requested_rate_hz = 0.0; // 0 = use the config default for the kind
        double granted_rate_hz = 0.0;
        std::string state_word{"idle"};
        std::vector<SensorStreamSlot> streams;
        bool delivering = false; // a stream pass is running (unsubscribe nulls slots)
    };

    SensorHubImpl(SensorBackend& backend, runtime::CompletionQueue& completions,
                  ui::UpdateScheduler& scheduler, SensorHubConfig config,
                  PermissionService* permissions);
    ~SensorHubImpl() = default;

    SensorHubImpl(const SensorHubImpl&) = delete;
    SensorHubImpl& operator=(const SensorHubImpl&) = delete;

    void start(SensorKind kind, double rate_hz);
    void stop(SensorKind kind);
    void request_fix();
    void on_app_state(AppState state);
    void pump();
    void refresh_capabilities();

    [[nodiscard]] SensorHub::StreamSubscription
    subscribe_stream(SensorKind kind, SensorHub::StreamCallback callback, void* context);
    // Releases one stream subscription by id; a late call (hub already gone, id unknown) is a
    // no-op, which is what makes `StreamSubscription` safe to release after hub destruction.
    void release_stream(SensorKind kind, std::uint64_t id) noexcept;

    [[nodiscard]] std::size_t kind_index(SensorKind kind) const noexcept {
        return static_cast<std::size_t>(static_cast<std::uint8_t>(kind));
    }
    [[nodiscard]] bool kind_valid(SensorKind kind) const noexcept {
        return kind_index(kind) < kSensorCount;
    }
    [[nodiscard]] double default_rate(SensorKind kind) const noexcept {
        return sensor_is_geolocation(kind) ? config_.geolocation_rate_hz : config_.default_rate_hz;
    }
    [[nodiscard]] double effective_rate(const KindState& slot, SensorKind kind) const noexcept {
        return slot.requested_rate_hz > 0.0 ? slot.requested_rate_hz : default_rate(kind);
    }
    [[nodiscard]] bool permissions_block(SensorKind kind);
    [[nodiscard]] bool need(const KindState& slot) const noexcept {
        return slot.explicit_holds > 0 || slot.stream_count > 0 || slot.fix_pending;
    }

    // --- producer side (HubSink, back-end thread) ------------------------------------------------

    void sink_sample(const SensorSample& sample);
    void sink_error(SensorKind kind, const SensorError& error);

    // --- UI side -------------------------------------------------------------------------------

    void drain_kind(SensorKind kind);
    // Surfaces every queued `on_error` on the UI thread. Called by `pump()` and by the
    // completion closure (an error wake has an empty ring, so `drain_kind` alone would miss it).
    void drain_errors();
    void note_error(SensorKind kind, const SensorError& error);
    void set_state(SensorKind kind, std::string_view word);
    void apply_latest(SensorKind kind, const SensorSample& sample);
    void reconcile(SensorKind kind);

    // The sink every `reconcile()` start passes to the back end. Member of the impl, so its
    // lifetime is the impl's and the back end's borrowed reference is valid while the impl is.
    // Defined in sensor_hub_sink.hpp; forward-declared here because KindState and HubSink are one
    // primary type per header and the sink is the impl's own.
    class HubSink;
    [[nodiscard]] HubSink& sink() noexcept;
    friend class HubSink;

    // Public state the hub's inline accessors read. Everything else is behind the methods above.
    SensorBackend* backend_ = nullptr;
    runtime::CompletionQueue* completions_ = nullptr;
    PermissionService* permissions_ = nullptr;
    SensorHubConfig config_{};
    SensorBackendCapabilities capabilities_{};

    std::array<KindState, kSensorCount> kinds_;
    Observable<GeoPosition> geolocation_cell_;
    Observable<double> latitude_cell_;
    Observable<double> longitude_cell_;
    Observable<double> altitude_cell_;
    Observable<double> accuracy_cell_;
    Observable<double> heading_cell_;
    Observable<double> speed_cell_;
    Observable<bool> has_fix_cell_;
    Observable<std::string> error_cell_;
    Observable<int> dropped_total_cell_;

    bool suspended_ = false;
    bool terminated_ = false;
    std::uint64_t next_stream_id_ = 1;
    std::uint64_t last_delivered_sequence_[kSensorCount]{};

    // Errors reported off-thread, drained on the UI thread (`drain_errors`).
    struct PendingError {
        SensorKind kind = SensorKind::Accelerometer;
        SensorError error{};
    };
    std::deque<PendingError> pending_errors_;

    // The one sink the back end delivers to (see `sink()` above). A `unique_ptr` because the
    // sink's definition lives in sensor_hub_sink.hpp and the impl must be complete at its own
    // destructor; constructed in the ctor body once `this` parameter of the impl exists.
    std::unique_ptr<HubSink> sink_;
};

} // namespace detail

} // namespace tessera::appfw
