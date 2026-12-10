// SPDX-License-Identifier: MIT
//
// `LiveService`: the live connection of ADR-112 / docs/specs/live-v1.md (issue #1535). One
// connection to a WebSocket or SignalR-compatible endpoint, with:
//
//   * topics as `Observable<LiveMessage>`: `subscribe(topic)` returns the observable that carries
//     the latest message of that topic (coalesced once per scheduler flush, like every Observable;
//     `LiveMessage::sequence` shows how many arrived), and puts the topic on the wire;
//   * the connection status as `Observable<LiveStatus>`;
//   * reconnect with capped exponential backoff on a `TimerQueue` (no sleeps, no wall clock), and
//     after `polling_after_failures` consecutive failed attempts a polling fallback: the status is
//     `Polling` and every `poll_interval_seconds` the invalidation matchers are invalidated (so
//     the queries refetch over HTTP) and `on_poll` runs, while reconnect attempts continue;
//   * invalidation to query refresh: `invalidate_on(topic, matcher)` invalidates the matcher on the
//     `QueryClient` for EVERY message of the topic (not coalesced), and again for every matcher
//     after a reconnect, because messages may have been missed while down;
//   * a silence watchdog (`server_timeout_seconds`): no frame for that long drops the connection.
//
// UI-thread object. It never blocks and reads time only from the injected clock. Destruction closes
// the transport and cancels its timers; nothing runs after it.
#pragma once

#include "tessera/appfw/live_codec.hpp"
#include "tessera/appfw/live_transport.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/query_client.hpp"
#include "tessera/appfw/query_types.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/data_store.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

enum class LiveStatus : std::uint8_t {
    Idle,         // never started
    Connecting,   // the first attempt, or the handshake after an open
    Connected,    // subscribed topics are live
    Reconnecting, // lost; waiting for the next attempt
    Polling,      // too many failures: queries refresh by polling while reconnects continue
    Closed,       // stopped by the app
};

[[nodiscard]] const char* live_status_name(LiveStatus status) noexcept;

// Why the service is polling (ADR-112 owner decision 2): a UI can say "cannot reach the server"
// (`NeverConnected`, for example a proxy that blocks WebSocket) or "the connection was lost"
// (`Dropped`). `None` whenever the status is not `Polling`.
enum class LivePollingReason : std::uint8_t { None, NeverConnected, Dropped };

[[nodiscard]] const char* live_polling_reason_name(LivePollingReason reason) noexcept;

struct LiveMessage {
    std::string payload;        // JSON text
    std::uint64_t sequence = 0; // 1-based count of messages on this topic

    [[nodiscard]] bool operator==(const LiveMessage&) const = default;
};

struct LiveConfig {
    LiveEndpoint endpoint;
    double reconnect_initial_seconds = 0.5;
    double reconnect_max_seconds = 30.0;
    double reconnect_multiplier = 2.0;
    // Optional spread: the delay is multiplied by (1 - jitter_fraction * random01()). Both default
    // off, so the schedule is deterministic unless an app injects a source.
    double jitter_fraction = 0.0;
    std::function<double()> random01;
    // Consecutive failed attempts before the polling fallback. 0 disables the fallback.
    std::uint32_t polling_after_failures = 3;
    double poll_interval_seconds = 15.0;
    std::function<void()> on_poll;
    // 0 disables the watchdog.
    double server_timeout_seconds = 0.0;
};

struct LiveStats {
    std::uint64_t connects = 0; // attempts started
    std::uint64_t opens = 0;    // connections that became usable
    std::uint64_t failures = 0; // attempts that ended without becoming usable, plus drops
    std::uint64_t messages = 0;
    std::uint64_t malformed = 0;
    std::uint64_t invalidations = 0; // matcher invalidations issued
    std::uint64_t resyncs = 0;       // reconnects that re-invalidated every matcher
    std::uint64_t polls = 0;
    std::uint64_t watchdog_drops = 0;
    std::uint64_t timer_refusals = 0;  // the timer queue was full: a reconnect did not arm
    std::uint64_t published = 0;       // client-to-server frames sent
    std::uint64_t publish_refused = 0; // publish() with no usable connection or a bad payload
};

class LiveService final : public LiveTransportSink {
public:
    // All borrowed except `codec`; they must outlive the service.
    LiveService(LiveTransport& transport, std::unique_ptr<LiveCodec> codec, runtime::Clock& clock,
                runtime::TimerQueue& timers, ui::UpdateScheduler& scheduler, LiveConfig config);
    ~LiveService() override;

    LiveService(const LiveService&) = delete;
    LiveService& operator=(const LiveService&) = delete;

    // Invalidation target. Optional; without it matchers are recorded but nothing is invalidated.
    void set_query_client(QueryClient* client) noexcept {
        queries_ = client;
    }

    // Idempotent. start() after stop() begins a fresh connection with a clean failure count.
    void start();
    void stop();

    [[nodiscard]] Observable<LiveStatus>& status() noexcept {
        return status_;
    }

    // Counts a reference; the same topic twice returns the same observable. An empty topic is an
    // error value. The observable lives until the last reference is released.
    [[nodiscard]] std::expected<Observable<LiveMessage>*, runtime::DataError>
    subscribe(const std::string& topic);
    bool unsubscribe(const std::string& topic);

    // Every message of `topic` invalidates `matcher`. The topic is subscribed on the wire for as
    // long as it has a matcher. An invalid matcher (no type or scope) is an error value.
    [[nodiscard]] std::expected<void, runtime::DataError> invalidate_on(const std::string& topic,
                                                                        QueryMatcher matcher);

    // Client to server: `payload` (JSON text) on `topic`. Errors are values: `invalid_topic`
    // (empty), `invalid_payload` (not JSON) and `not_connected` (the handshake is not complete).
    // There is no outbox: a message published while down is refused, counted in `publish_refused`,
    // and the caller decides whether to retry (a UI shows `status()` and disables the control).
    [[nodiscard]] std::expected<void, runtime::DataError> publish(const std::string& topic,
                                                                  std::string_view payload);

    // Consecutive failed attempts since the last usable connection (the reconnect state as a
    // cell: 0 while connected, 1.. while reconnecting or polling). Coalesced like every Observable.
    [[nodiscard]] Observable<std::uint32_t>& failures() noexcept {
        return failure_cell_;
    }

    // Derived from the status and whether a connection has worked since start(), so it can never
    // disagree with them; it changes only together with `status()`.
    [[nodiscard]] LivePollingReason polling_reason() const noexcept {
        if (status_.get() != LiveStatus::Polling) {
            return LivePollingReason::None;
        }
        return has_been_usable_ ? LivePollingReason::Dropped : LivePollingReason::NeverConnected;
    }

    [[nodiscard]] const LiveStats& stats() const noexcept {
        return stats_;
    }
    // The delay the next reconnect would wait, in seconds (0 before any failure).
    [[nodiscard]] double next_reconnect_delay_seconds() const noexcept;

    // LiveTransportSink
    void on_open() override;
    void on_frame(std::string_view text) override;
    void on_closed(bool clean, std::string_view reason) override;

private:
    struct Topic {
        explicit Topic(ui::UpdateScheduler& scheduler)
            : observable(scheduler, LiveMessage{}) {}
        Observable<LiveMessage> observable;
        std::size_t refs = 0;
        std::vector<QueryMatcher> matchers;
        std::uint64_t sequence = 0;

        [[nodiscard]] bool wired() const noexcept {
            return refs > 0 || !matchers.empty();
        }
    };

    Topic& topic_entry(const std::string& name);
    void maybe_drop_topic(const std::string& name);
    void attempt_connect();
    void connection_usable();
    void connection_ended(bool was_usable);
    void schedule_reconnect();
    void enter_polling();
    void poll_tick();
    void invalidate_all();
    void invalidate_topic(const Topic& topic);
    void send_frame(const std::string& frame);
    void arm_watchdog(double delay_seconds);
    void watchdog_tick();
    void cancel_timer(std::optional<runtime::TimerId>& slot);
    void drop_connection();
    void handle(const LiveEvent& event);
    void set_failures(std::uint32_t count);

    LiveTransport* transport_;
    std::unique_ptr<LiveCodec> codec_;
    runtime::Clock* clock_;
    runtime::TimerQueue* timers_;
    ui::UpdateScheduler* scheduler_;
    LiveConfig config_;
    QueryClient* queries_ = nullptr;

    Observable<LiveStatus> status_;
    Observable<std::uint32_t> failure_cell_;
    std::map<std::string, std::unique_ptr<Topic>> topics_;
    LiveStats stats_;

    bool running_ = false;
    bool active_ = false; // a transport connection exists (pending or open)
    bool usable_ = false; // handshake complete, topics may be sent
    bool has_been_usable_ = false;
    std::uint32_t failures_ = 0;
    double last_frame_seconds_ = 0.0;
    std::optional<runtime::TimerId> reconnect_timer_;
    std::optional<runtime::TimerId> poll_timer_;
    std::optional<runtime::TimerId> watchdog_timer_;
};

} // namespace tessera::appfw
