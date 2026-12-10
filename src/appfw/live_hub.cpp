// SPDX-License-Identifier: MIT

#include "tessera/appfw/live_hub.hpp"

#include <utility>

namespace tessera::appfw {

LiveServiceHub::LiveServiceHub(LiveService& service, ui::UpdateScheduler& scheduler)
    : service_(&service),
      scheduler_(&scheduler),
      status_(scheduler, live_status_name(service.status().get())),
      connected_(scheduler, service.status().get() == LiveStatus::Connected),
      failures_(scheduler, static_cast<int>(service.failures().get())),
      error_(scheduler, std::string{}),
      polling_reason_(scheduler, live_polling_reason_name(service.polling_reason())) {
    status_subscription_ = service.status().subscribe(&LiveServiceHub::on_status, this);
    failures_subscription_ = service.failures().subscribe(&LiveServiceHub::on_failures, this);
}

LiveServiceHub::~LiveServiceHub() {
    for (auto& [name, item] : entries_) {
        item->subscription.unsubscribe();
        if (item->wired) {
            (void)service_->unsubscribe(name);
        }
    }
}

void LiveServiceHub::on_status(void* context, const LiveStatus& status) {
    auto* hub = static_cast<LiveServiceHub*>(context);
    hub->status_.set(std::string(live_status_name(status)));
    hub->connected_.set(status == LiveStatus::Connected);
    hub->polling_reason_.set(
        std::string(live_polling_reason_name(hub->service_->polling_reason())));
}

void LiveServiceHub::on_failures(void* context, const std::uint32_t& failures) {
    static_cast<LiveServiceHub*>(context)->failures_.set(static_cast<int>(failures));
}

void LiveServiceHub::on_message(void* context, const LiveMessage& message) {
    auto* item = static_cast<Entry*>(context);
    item->payload.set(message.payload);
    item->count.set(static_cast<int>(message.sequence));
}

void LiveServiceHub::connect() {
    service_->start();
}

void LiveServiceHub::disconnect() {
    service_->stop();
}

void LiveServiceHub::note(const std::expected<void, runtime::DataError>& result) {
    error_.set(result.has_value() ? std::string{} : result.error().code);
}

void LiveServiceHub::publish(std::string_view topic, std::string_view payload) {
    note(service_->publish(std::string(topic), payload));
}

void LiveServiceHub::invalidate_on(std::string_view topic, std::string_view type,
                                   std::string_view scope) {
    QueryMatcher matcher;
    matcher.type = std::string(type);
    matcher.scope = std::string(scope);
    note(service_->invalidate_on(std::string(topic), std::move(matcher)));
}

LiveServiceHub::Entry& LiveServiceHub::entry(std::string_view key) {
    const auto found = entries_.find(key);
    if (found != entries_.end()) {
        return *found->second;
    }
    auto item = std::make_unique<Entry>(*scheduler_, *this, std::string(key));
    Entry& ref = *item;
    entries_.emplace(std::string(key), std::move(item));
    const auto subscribed = service_->subscribe(ref.name);
    if (subscribed.has_value()) {
        ref.wired = true;
        ref.subscription = (*subscribed)->subscribe(&LiveServiceHub::on_message, &ref);
        // A message that arrived before this hub looked at the topic is still the latest one.
        const LiveMessage& latest = (*subscribed)->get();
        if (latest.sequence != 0) {
            on_message(&ref, latest);
        }
    } else {
        note(std::unexpected(subscribed.error()));
    }
    return ref;
}

Observable<std::string>& LiveServiceHub::topic(std::string_view key) {
    return entry(key).payload;
}

Observable<int>& LiveServiceHub::count(std::string_view key) {
    return entry(key).count;
}

} // namespace tessera::appfw
