// SPDX-License-Identifier: MIT

#include "tessera/appfw/live_service.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::appfw {

const char* live_status_name(LiveStatus status) noexcept {
    switch (status) {
    case LiveStatus::Idle:
        return "idle";
    case LiveStatus::Connecting:
        return "connecting";
    case LiveStatus::Connected:
        return "connected";
    case LiveStatus::Reconnecting:
        return "reconnecting";
    case LiveStatus::Polling:
        return "polling";
    case LiveStatus::Closed:
        return "closed";
    }
    return "idle";
}

const char* live_polling_reason_name(LivePollingReason reason) noexcept {
    switch (reason) {
    case LivePollingReason::None:
        return "";
    case LivePollingReason::NeverConnected:
        return "never_connected";
    case LivePollingReason::Dropped:
        return "dropped";
    }
    return "";
}

LiveService::LiveService(LiveTransport& transport, std::unique_ptr<LiveCodec> codec,
                         runtime::Clock& clock, runtime::TimerQueue& timers,
                         ui::UpdateScheduler& scheduler, LiveConfig config)
    : transport_(&transport),
      codec_(std::move(codec)),
      clock_(&clock),
      timers_(&timers),
      scheduler_(&scheduler),
      config_(std::move(config)),
      status_(scheduler, LiveStatus::Idle),
      failure_cell_(scheduler, 0) {}

void LiveService::set_failures(std::uint32_t count) {
    failures_ = count;
    failure_cell_.set(count);
}

LiveService::~LiveService() {
    cancel_timer(reconnect_timer_);
    cancel_timer(poll_timer_);
    cancel_timer(watchdog_timer_);
    if (active_) {
        transport_->close();
    }
}

void LiveService::cancel_timer(std::optional<runtime::TimerId>& slot) {
    if (slot.has_value()) {
        timers_->cancel(*slot);
        slot.reset();
    }
}

void LiveService::start() {
    if (running_) {
        return;
    }
    running_ = true;
    set_failures(0);
    has_been_usable_ = false;
    status_.set(LiveStatus::Connecting);
    attempt_connect();
}

void LiveService::stop() {
    if (!running_) {
        return;
    }
    running_ = false;
    cancel_timer(reconnect_timer_);
    cancel_timer(poll_timer_);
    cancel_timer(watchdog_timer_);
    drop_connection();
    status_.set(LiveStatus::Closed);
}

void LiveService::drop_connection() {
    if (active_) {
        transport_->close();
    }
    active_ = false;
    usable_ = false;
}

std::expected<Observable<LiveMessage>*, runtime::DataError>
LiveService::subscribe(const std::string& topic) {
    if (topic.empty()) {
        return std::unexpected(runtime::DataError{"invalid_topic", "topic name is empty"});
    }
    const bool was_wired = topics_.contains(topic) && topics_.at(topic)->wired();
    Topic& entry = topic_entry(topic);
    ++entry.refs;
    if (!was_wired && usable_) {
        send_frame(codec_->subscribe(topic));
    }
    return &entry.observable;
}

bool LiveService::unsubscribe(const std::string& topic) {
    const auto found = topics_.find(topic);
    if (found == topics_.end() || found->second->refs == 0) {
        return false;
    }
    --found->second->refs;
    maybe_drop_topic(topic);
    return true;
}

std::expected<void, runtime::DataError> LiveService::invalidate_on(const std::string& topic,
                                                                   QueryMatcher matcher) {
    if (topic.empty()) {
        return std::unexpected(runtime::DataError{"invalid_topic", "topic name is empty"});
    }
    if (!matcher.valid()) {
        return std::unexpected(runtime::DataError{
            "missing_scope", "an invalidation matcher needs a type and a scope"});
    }
    const bool was_wired = topics_.contains(topic) && topics_.at(topic)->wired();
    Topic& entry = topic_entry(topic);
    entry.matchers.push_back(std::move(matcher));
    if (!was_wired && usable_) {
        send_frame(codec_->subscribe(topic));
    }
    return {};
}

std::expected<void, runtime::DataError> LiveService::publish(const std::string& topic,
                                                             std::string_view payload) {
    if (topic.empty()) {
        return std::unexpected(runtime::DataError{"invalid_topic", "topic name is empty"});
    }
    if (!usable_) {
        ++stats_.publish_refused;
        return std::unexpected(
            runtime::DataError{"not_connected", "the live connection is not usable"});
    }
    const std::string frame = codec_->publish(topic, payload);
    if (frame.empty()) {
        ++stats_.publish_refused;
        return std::unexpected(runtime::DataError{"invalid_payload", "the payload is not JSON"});
    }
    if (!transport_->send(frame)) {
        ++stats_.publish_refused;
        return std::unexpected(
            runtime::DataError{"not_connected", "the transport refused the frame"});
    }
    ++stats_.published;
    return {};
}

LiveService::Topic& LiveService::topic_entry(const std::string& name) {
    auto found = topics_.find(name);
    if (found == topics_.end()) {
        found = topics_.emplace(name, std::make_unique<Topic>(*scheduler_)).first;
    }
    return *found->second;
}

void LiveService::maybe_drop_topic(const std::string& name) {
    const auto found = topics_.find(name);
    if (found == topics_.end() || found->second->wired()) {
        return;
    }
    if (usable_) {
        send_frame(codec_->unsubscribe(name));
    }
    topics_.erase(found);
}

void LiveService::send_frame(const std::string& frame) {
    if (!frame.empty()) {
        (void)transport_->send(frame);
    }
}

double LiveService::next_reconnect_delay_seconds() const noexcept {
    if (failures_ == 0) {
        return 0.0;
    }
    const double raw =
        config_.reconnect_initial_seconds *
        std::pow(std::max(1.0, config_.reconnect_multiplier), static_cast<double>(failures_ - 1));
    return std::min(raw, config_.reconnect_max_seconds);
}

void LiveService::attempt_connect() {
    ++stats_.connects;
    codec_->reset();
    usable_ = false;
    active_ = transport_->connect(config_.endpoint, *this);
    if (!active_) {
        connection_ended(false);
    }
}

void LiveService::on_open() {
    if (!active_ || !running_) {
        return;
    }
    last_frame_seconds_ = clock_->now_seconds();
    arm_watchdog(config_.server_timeout_seconds);
    const std::string hello = codec_->handshake();
    if (hello.empty()) {
        connection_usable();
        return;
    }
    send_frame(hello);
}

void LiveService::connection_usable() {
    usable_ = true;
    ++stats_.opens;
    set_failures(0);
    cancel_timer(poll_timer_);
    cancel_timer(reconnect_timer_);
    status_.set(LiveStatus::Connected);
    for (const auto& [name, topic] : topics_) {
        if (topic->wired()) {
            send_frame(codec_->subscribe(name));
        }
    }
    if (has_been_usable_) {
        // Messages may have been missed while down; every mapped query refetches once.
        ++stats_.resyncs;
        invalidate_all();
    }
    has_been_usable_ = true;
}

void LiveService::on_frame(std::string_view text) {
    if (!active_ || !running_) {
        return;
    }
    last_frame_seconds_ = clock_->now_seconds();
    for (const LiveEvent& event : codec_->decode(text)) {
        if (!active_) {
            break; // a handler closed the connection
        }
        handle(event);
    }
}

void LiveService::handle(const LiveEvent& event) {
    switch (event.kind) {
    case LiveEvent::Kind::HandshakeOk:
        if (!usable_) {
            connection_usable();
        }
        break;
    case LiveEvent::Kind::HandshakeError:
        drop_connection();
        connection_ended(false);
        break;
    case LiveEvent::Kind::Message: {
        const auto found = topics_.find(event.topic);
        if (found == topics_.end() || !found->second->wired()) {
            break; // a topic nobody listens to
        }
        ++stats_.messages;
        Topic& topic = *found->second;
        topic.observable.set(LiveMessage{event.payload, ++topic.sequence});
        invalidate_topic(topic);
        break;
    }
    case LiveEvent::Kind::Ping:
        send_frame(codec_->ping_reply());
        break;
    case LiveEvent::Kind::Close: {
        const bool was_usable = usable_;
        drop_connection();
        connection_ended(was_usable);
        break;
    }
    case LiveEvent::Kind::Malformed:
        ++stats_.malformed;
        break;
    }
}

void LiveService::on_closed(bool /*clean*/, std::string_view /*reason*/) {
    if (!active_ || !running_) {
        return;
    }
    const bool was_usable = usable_;
    active_ = false;
    usable_ = false;
    cancel_timer(watchdog_timer_);
    connection_ended(was_usable);
}

void LiveService::connection_ended(bool was_usable) {
    if (!running_) {
        return;
    }
    cancel_timer(watchdog_timer_);
    set_failures(was_usable ? 1 : failures_ + 1); // a connection that worked restarts the schedule
    ++stats_.failures;
    if (config_.polling_after_failures > 0 && failures_ >= config_.polling_after_failures) {
        enter_polling();
    } else {
        status_.set(LiveStatus::Reconnecting);
    }
    schedule_reconnect();
}

void LiveService::schedule_reconnect() {
    double delay = next_reconnect_delay_seconds();
    if (config_.jitter_fraction > 0.0 && config_.random01) {
        delay *= 1.0 - std::clamp(config_.jitter_fraction, 0.0, 1.0) * config_.random01();
    }
    cancel_timer(reconnect_timer_);
    reconnect_timer_ = timers_->schedule_one_shot(clock_->now_seconds() + delay, [this] {
        reconnect_timer_.reset();
        if (running_ && !active_) {
            attempt_connect();
        }
    });
    if (!reconnect_timer_.has_value()) {
        ++stats_.timer_refusals; // a full queue: the app must stop() and start() to retry
    }
}

void LiveService::enter_polling() {
    const bool already = status_.get() == LiveStatus::Polling;
    status_.set(LiveStatus::Polling);
    if (!already) {
        poll_tick(); // data may have been missed; refresh once now, then on the interval
    }
}

void LiveService::poll_tick() {
    cancel_timer(poll_timer_);
    ++stats_.polls;
    invalidate_all();
    if (config_.on_poll) {
        config_.on_poll();
    }
    if (config_.poll_interval_seconds > 0.0) {
        poll_timer_ = timers_->schedule_one_shot(
            clock_->now_seconds() + config_.poll_interval_seconds, [this] {
                poll_timer_.reset();
                if (running_ && status_.get() == LiveStatus::Polling) {
                    poll_tick();
                }
            });
    }
}

void LiveService::invalidate_topic(const Topic& topic) {
    if (queries_ == nullptr) {
        return;
    }
    for (const QueryMatcher& matcher : topic.matchers) {
        ++stats_.invalidations;
        queries_->invalidate(matcher);
    }
}

void LiveService::invalidate_all() {
    for (const auto& [name, topic] : topics_) {
        invalidate_topic(*topic);
    }
}

void LiveService::arm_watchdog(double delay_seconds) {
    cancel_timer(watchdog_timer_);
    if (config_.server_timeout_seconds <= 0.0) {
        return;
    }
    watchdog_timer_ = timers_->schedule_one_shot(clock_->now_seconds() + delay_seconds,
                                                 [this] { watchdog_tick(); });
}

void LiveService::watchdog_tick() {
    watchdog_timer_.reset();
    if (!active_ || !running_) {
        return;
    }
    const double silent = clock_->now_seconds() - last_frame_seconds_;
    if (silent + 1e-9 < config_.server_timeout_seconds) {
        arm_watchdog(config_.server_timeout_seconds - silent);
        return;
    }
    ++stats_.watchdog_drops;
    const bool was_usable = usable_;
    drop_connection();
    connection_ended(was_usable);
}

} // namespace tessera::appfw
