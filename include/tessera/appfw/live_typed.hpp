// SPDX-License-Identifier: MIT
//
// `LiveTypedTopic<T>`: a topic of a `LiveService` as a typed `Observable<std::optional<T>>`
// (ADR-114 section 2). It is what an app-owned service exposes for a typed message, so TSX reads it
// as `useObservable(orders.latest)` with the record's fields (`ui/services.json` lists it as
// `"type": "optional<Order>"`), and publishes through `publish(value)`.
//
// The decoder and encoder are the app's: a function from JSON text to `T` (or no value for a
// payload it rejects) and back. A rejected payload keeps the previous value and counts in
// `decode_failures()`; it is never an exception. Generating the pair from a declared record is the
// follow-up the typed data layer (ADR-108) shares.
//
// The topic is subscribed for the object's life, so a message is seen even before a component
// mounts; the observable coalesces per flush like every Observable (the latest message wins).
#pragma once

#include "tessera/appfw/live_service.hpp"
#include "tessera/appfw/observable.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::appfw {

template<typename T> class LiveTypedTopic {
public:
    using Decoder = std::function<std::optional<T>(std::string_view)>;
    using Encoder = std::function<std::string(const T&)>;

    LiveTypedTopic(LiveService& service, ui::UpdateScheduler& scheduler, std::string topic,
                   Decoder decode, Encoder encode = {})
        : service_(&service),
          topic_(std::move(topic)),
          decode_(std::move(decode)),
          encode_(std::move(encode)),
          latest_(scheduler, std::nullopt) {
        const auto source = service.subscribe(topic_);
        if (source.has_value()) {
            wired_ = true;
            subscription_ = (*source)->subscribe(&LiveTypedTopic::on_message, this);
            if ((*source)->get().sequence != 0) {
                on_message(this, (*source)->get());
            }
        }
    }

    ~LiveTypedTopic() {
        subscription_.unsubscribe();
        if (wired_) {
            (void)service_->unsubscribe(topic_);
        }
    }

    LiveTypedTopic(const LiveTypedTopic&) = delete;
    LiveTypedTopic& operator=(const LiveTypedTopic&) = delete;

    [[nodiscard]] Observable<std::optional<T>>& latest() noexcept {
        return latest_;
    }
    // Encodes with the app's encoder and publishes on the topic. Without an encoder: `no_encoder`.
    [[nodiscard]] std::expected<void, runtime::DataError> publish(const T& value) {
        if (!encode_) {
            return std::unexpected(runtime::DataError{"no_encoder", "the topic has no encoder"});
        }
        return service_->publish(topic_, encode_(value));
    }
    [[nodiscard]] std::uint64_t decode_failures() const noexcept {
        return decode_failures_;
    }

private:
    static void on_message(void* context, const LiveMessage& message) {
        auto* self = static_cast<LiveTypedTopic*>(context);
        std::optional<T> value = self->decode_(message.payload);
        if (!value.has_value()) {
            ++self->decode_failures_;
            return;
        }
        self->latest_.set(std::move(value));
    }

    LiveService* service_;
    std::string topic_;
    Decoder decode_;
    Encoder encode_;
    Observable<std::optional<T>> latest_;
    typename Observable<LiveMessage>::Subscription subscription_;
    bool wired_ = false;
    std::uint64_t decode_failures_ = 0;
};

} // namespace tessera::appfw
