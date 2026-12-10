// SPDX-License-Identifier: MIT
//
// `LiveHub`: the service interface TSX reaches the live connection through (ADR-112, ADR-114
// section 1; issue #1535). `LiveService` is the engine (transport, reconnect, polling,
// invalidation); the hub is its TSX-facing face, written in the vocabulary a component can use:
//
//   const live = useService<LiveHub>();
//   const status = useObservable(live.status);          // "idle" | "connecting" | "connected" |
//                                                       // "reconnecting" | "polling" | "closed"
//   const orders = useObservable(live.topic("orders")); // the latest payload, JSON text
//   <Button onClick={() => live.publish("orders", `{"id":${id}}`)} />
//
// Every member is a scalar cell or a fire-and-forget call, because a handler cannot catch: a
// refused request (not connected, a payload that is not JSON, an empty topic) is the `error` cell,
// the code of the last refusal, cleared by the next accepted request. Typed messages are not
// decoded here: `LiveTypedTopic<T>` (live_typed.hpp) is the typed observable an app-owned service
// declares in `ui/services.json`.
//
// `LiveServiceHub` is the default implementation over a `LiveService`, which must outlive it. The
// keyed observables (`topic`, `count`) put the topic on the wire at their first use (mount time,
// never in a frame) and keep it until the hub dies, so their addresses are stable for the hub's
// life.
#pragma once

#include "tessera/appfw/live_service.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_id.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::appfw {

class LiveHub {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.live");

    virtual ~LiveHub() = default;

    // Start and stop the connection (idempotent, like LiveService::start/stop).
    virtual void connect() = 0;
    virtual void disconnect() = 0;
    // `payload` is JSON text. Refusals land in `error()`.
    virtual void publish(std::string_view topic, std::string_view payload) = 0;
    // Every message of `topic` (and every resync or poll) invalidates the queries of `type` and
    // `scope` on the app's QueryClient. An empty type or scope is `missing_scope` in `error()`.
    virtual void invalidate_on(std::string_view topic, std::string_view type,
                               std::string_view scope) = 0;

    // The reconnect state as cells.
    [[nodiscard]] virtual Observable<std::string>& status() noexcept = 0;
    [[nodiscard]] virtual Observable<bool>& connected() noexcept = 0;
    // Consecutive failed attempts since the last usable connection (0 while connected).
    [[nodiscard]] virtual Observable<int>& failures() noexcept = 0;
    [[nodiscard]] virtual Observable<std::string>& error() noexcept = 0;
    // "" unless the status is "polling"; then "never_connected" or "dropped"
    // (live_polling_reason_name).
    [[nodiscard]] virtual Observable<std::string>& polling_reason() noexcept = 0;
    // The latest payload of `key` (empty before the first message) and how many arrived.
    [[nodiscard]] virtual Observable<std::string>& topic(std::string_view key) = 0;
    [[nodiscard]] virtual Observable<int>& count(std::string_view key) = 0;
};

class LiveServiceHub final : public LiveHub {
public:
    LiveServiceHub(LiveService& service, ui::UpdateScheduler& scheduler);
    ~LiveServiceHub() override;

    LiveServiceHub(const LiveServiceHub&) = delete;
    LiveServiceHub& operator=(const LiveServiceHub&) = delete;

    void connect() override;
    void disconnect() override;
    void publish(std::string_view topic, std::string_view payload) override;
    void invalidate_on(std::string_view topic, std::string_view type,
                       std::string_view scope) override;

    [[nodiscard]] Observable<std::string>& status() noexcept override {
        return status_;
    }
    [[nodiscard]] Observable<bool>& connected() noexcept override {
        return connected_;
    }
    [[nodiscard]] Observable<int>& failures() noexcept override {
        return failures_;
    }
    [[nodiscard]] Observable<std::string>& error() noexcept override {
        return error_;
    }
    [[nodiscard]] Observable<std::string>& polling_reason() noexcept override {
        return polling_reason_;
    }
    [[nodiscard]] Observable<std::string>& topic(std::string_view key) override;
    [[nodiscard]] Observable<int>& count(std::string_view key) override;

private:
    struct Entry {
        Entry(ui::UpdateScheduler& scheduler, LiveServiceHub& owner_in, std::string name_in)
            : payload(scheduler, std::string{}),
              count(scheduler, 0),
              owner(&owner_in),
              name(std::move(name_in)) {}
        Observable<std::string> payload;
        Observable<int> count;
        Observable<LiveMessage>::Subscription subscription;
        LiveServiceHub* owner;
        std::string name;
        bool wired = false;
    };

    Entry& entry(std::string_view key);
    void note(const std::expected<void, runtime::DataError>& result);
    static void on_status(void* context, const LiveStatus& status);
    static void on_failures(void* context, const std::uint32_t& failures);
    static void on_message(void* context, const LiveMessage& message);

    LiveService* service_;
    ui::UpdateScheduler* scheduler_;
    Observable<std::string> status_;
    Observable<bool> connected_;
    Observable<int> failures_;
    Observable<std::string> error_;
    Observable<std::string> polling_reason_;
    Observable<LiveStatus>::Subscription status_subscription_;
    Observable<std::uint32_t>::Subscription failures_subscription_;
    std::map<std::string, std::unique_ptr<Entry>, std::less<>> entries_;
};

} // namespace tessera::appfw
