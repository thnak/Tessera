// SPDX-License-Identifier: MIT
//
// `FakeLiveHub`: the in-process double of `LiveHub` (ADR-114). A component test provides it
// (`TestApp::provide<LiveHub>(fake)`) and drives the connection by hand: `set_status`, `deliver`,
// `set_failures`, then reads what the component called (`published()`, `invalidations()`). It uses
// no transport, clock or thread, so a test of a TSX component that reads live data needs none of
// them. Behavior tests of the real reconnect machine use `LiveService` with `FakeLiveTransport`.
#pragma once

#include "tessera/appfw/live_hub.hpp"

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

class FakeLiveHub final : public LiveHub {
public:
    struct Published {
        std::string topic;
        std::string payload;
        bool operator==(const Published&) const = default;
    };
    struct Invalidation {
        std::string topic;
        std::string type;
        std::string scope;
        bool operator==(const Invalidation&) const = default;
    };

    explicit FakeLiveHub(ui::UpdateScheduler& scheduler)
        : scheduler_(&scheduler),
          status_(scheduler, "idle"),
          connected_(scheduler, false),
          failures_(scheduler, 0),
          error_(scheduler, std::string{}),
          polling_reason_(scheduler, std::string{}) {}

    void connect() override {
        ++connects_;
        set_status("connecting");
    }
    void disconnect() override {
        ++disconnects_;
        set_status("closed");
    }
    void publish(std::string_view topic, std::string_view payload) override {
        if (!connected_.get()) {
            error_.set("not_connected");
            return;
        }
        error_.set(std::string{});
        published_.push_back({std::string(topic), std::string(payload)});
    }
    void invalidate_on(std::string_view topic, std::string_view type,
                       std::string_view scope) override {
        invalidations_.push_back({std::string(topic), std::string(type), std::string(scope)});
    }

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
    [[nodiscard]] Observable<std::string>& topic(std::string_view key) override {
        return slot(key).payload;
    }
    [[nodiscard]] Observable<int>& count(std::string_view key) override {
        return slot(key).count;
    }

    // --- the test's side -------------------------------------------------------------------------

    // `name` is one of the six `live_status_name` spellings; `connected` follows it.
    void set_status(std::string_view name) {
        status_.set(std::string(name));
        connected_.set(name == "connected");
    }
    // "never_connected" or "dropped" while the status is "polling", "" otherwise.
    void set_polling_reason(std::string_view reason) {
        polling_reason_.set(std::string(reason));
    }
    void set_failures(int count) {
        failures_.set(count);
    }
    // A server message on `key`: the latest payload and the running count.
    void deliver(std::string_view key, std::string_view payload) {
        Slot& item = slot(key);
        item.payload.set(std::string(payload));
        item.count.set(item.count.get() + 1);
    }

    [[nodiscard]] const std::vector<Published>& published() const noexcept {
        return published_;
    }
    [[nodiscard]] const std::vector<Invalidation>& invalidations() const noexcept {
        return invalidations_;
    }
    [[nodiscard]] int connects() const noexcept {
        return connects_;
    }
    [[nodiscard]] int disconnects() const noexcept {
        return disconnects_;
    }

private:
    struct Slot {
        explicit Slot(ui::UpdateScheduler& scheduler)
            : payload(scheduler, std::string{}),
              count(scheduler, 0) {}
        Observable<std::string> payload;
        Observable<int> count;
    };

    Slot& slot(std::string_view key) {
        const auto found = slots_.find(key);
        if (found != slots_.end()) {
            return *found->second;
        }
        return *slots_.emplace(std::string(key), std::make_unique<Slot>(*scheduler_)).first->second;
    }

    ui::UpdateScheduler* scheduler_;
    Observable<std::string> status_;
    Observable<bool> connected_;
    Observable<int> failures_;
    Observable<std::string> error_;
    Observable<std::string> polling_reason_;
    std::map<std::string, std::unique_ptr<Slot>, std::less<>> slots_;
    std::vector<Published> published_;
    std::vector<Invalidation> invalidations_;
    int connects_ = 0;
    int disconnects_ = 0;
};

} // namespace tessera::appfw
