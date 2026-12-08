// SPDX-License-Identifier: MIT

#include "query_client_core.hpp"
#include "tessera/appfw/query_client.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tessera::appfw {
namespace detail {

QueryCore::QueryCore(HttpService& http, runtime::DataStore& store, runtime::Clock& clock,
                     runtime::TimerQueue& timers)
    : http_(&http),
      store_(&store),
      clock_(&clock),
      timers_(&timers) {}

QueryCore::~QueryCore() {
    for (auto& entry : entries_) {
        cancel_timer(*entry);
        if (entry->in_flight && entry->ticket) {
            http_->cancel(entry->ticket);
        }
    }
}

QueryEntry* QueryCore::find(QueryId id) {
    const auto it = std::ranges::find_if(entries_, [id](const auto& e) { return e->id == id; });
    return it == entries_.end() ? nullptr : it->get();
}

const QueryEntry* QueryCore::find(QueryId id) const {
    const auto it = std::ranges::find_if(entries_, [id](const auto& e) { return e->id == id; });
    return it == entries_.end() ? nullptr : it->get();
}

std::expected<QueryId, runtime::DataError> QueryCore::add(QueryClient::Erased erased) {
    if (erased.key.type.empty() || erased.key.scope.empty()) {
        return std::unexpected(runtime::DataError{
            "missing_scope",
            "a query key needs a type and a user/tenant scope (ADR-075 section 3)"});
    }
    if (!erased.request || !erased.settle) {
        return std::unexpected(runtime::DataError{"invalid_query", "query has no request builder"});
    }
    for (auto& existing : entries_) {
        if (existing->key == erased.key && !existing->pending_remove) {
            ++existing->refs;
            return existing->id;
        }
    }
    auto entry = std::make_unique<QueryEntry>();
    entry->id = QueryId{next_id_++};
    entry->key = std::move(erased.key);
    entry->request = std::move(erased.request);
    entry->settle = std::move(erased.settle);
    entry->policy = erased.policy;
    const QueryId id = entry->id;
    entries_.push_back(std::move(entry));
    return id;
}

void QueryCore::erase(QueryId id) {
    std::erase_if(entries_, [id](const auto& e) { return e->id == id; });
}

bool QueryCore::remove(QueryId id) {
    QueryEntry* entry = find(id);
    if (entry == nullptr || entry->pending_remove) {
        return false;
    }
    if (--entry->refs > 0) {
        return true;
    }
    cancel_timer(*entry);
    entry->observers = 0;
    if (entry->in_flight) {
        // The service answers a cancelled request with `Cancelled`; on_result erases the entry.
        entry->pending_remove = true;
        if (entry->ticket) {
            http_->cancel(entry->ticket);
        }
        return true;
    }
    erase(id);
    return true;
}

bool QueryCore::needs_fetch(const QueryEntry& entry) const {
    const runtime::DataSnapshot snapshot = store_->snapshot(entry.key);
    if (!snapshot.has_value() || snapshot.status == runtime::DataStatus::Error ||
        entry.invalidated) {
        return true;
    }
    return clock_->now_seconds() - snapshot.updated_at >= entry.policy.stale_time_seconds;
}

bool QueryCore::start_fetch(QueryEntry& entry) {
    if (!entry.policy.enabled || entry.pending_remove) {
        return false;
    }
    if (entry.in_flight) {
        ++stats_.fetches_deduped;
        return false;
    }
    cancel_timer(entry);
    entry.invalidated = false;
    entry.handle = store_->begin_fetch(entry.key);
    entry.in_flight = true;
    ++stats_.fetches_started;
    ++stats_.in_flight;
    const QueryId id = entry.id;
    auto submitted = http_->submit(entry.request(), entry.handle.token(),
                                   [weak = weak_from_this(), id](NetResult result) {
                                       if (auto self = weak.lock()) {
                                           self->on_result(id, std::move(result));
                                       }
                                   });
    // A service that completed inline already settled this entry; do not overwrite its state.
    QueryEntry* current = find(id);
    if (current == nullptr || !current->in_flight) {
        return true;
    }
    if (!submitted.has_value()) {
        current->in_flight = false;
        --stats_.in_flight;
        ++stats_.fetches_failed;
        current->handle.fail(runtime::DataError{
            std::string(net_error_kind_name(submitted.error().kind)), submitted.error().message});
        current->handle = {};
        arm_timer(*current);
        return false;
    }
    current->ticket = *submitted;
    return true;
}

void QueryCore::on_result(QueryId id, NetResult result) {
    QueryEntry* entry = find(id);
    if (entry == nullptr || !entry->in_flight) {
        return;
    }
    entry->in_flight = false;
    entry->ticket = {};
    --stats_.in_flight;
    runtime::FetchHandle handle = std::move(entry->handle);
    entry->handle = {};
    bool ok = false;
    if (!result.has_value()) {
        // A superseded or removed fetch ends as `Cancelled`; `fail` then returns false (the store
        // already discarded it) and the counter is not a failure of the query.
        const bool accepted = handle.fail(runtime::DataError{
            std::string(net_error_kind_name(result.error().kind)), result.error().message});
        stats_.fetches_failed += accepted ? 1 : 0;
    } else if (result->status < 200 || result->status >= 300) {
        ++stats_.fetches_failed;
        handle.fail(runtime::DataError{"http_" + std::to_string(result->status),
                                       "HTTP " + std::to_string(result->status)});
    } else {
        ok = entry->settle(handle, *result);
        ++(ok ? stats_.fetches_succeeded : stats_.fetches_failed);
    }
    if (entry->pending_remove) {
        erase(id);
        return;
    }
    // An invalidation that arrived during the flight made this result stale: fetch again.
    if (entry->invalidated && entry->observers > 0) {
        start_fetch(*entry);
        return;
    }
    arm_timer(*entry);
}

void QueryCore::arm_timer(QueryEntry& entry) {
    if (entry.timer.has_value() || entry.observers == 0 || !entry.policy.enabled ||
        entry.policy.refetch_interval_seconds <= 0.0 || entry.in_flight) {
        return;
    }
    const QueryId id = entry.id;
    entry.timer =
        timers_->schedule_one_shot(clock_->now_seconds() + entry.policy.refetch_interval_seconds,
                                   [weak = weak_from_this(), id]() {
                                       if (auto self = weak.lock()) {
                                           self->on_timer(id);
                                       }
                                   });
    if (!entry.timer.has_value()) {
        ++stats_.timer_refusals;
    }
}

void QueryCore::cancel_timer(QueryEntry& entry) {
    if (entry.timer.has_value()) {
        timers_->cancel(*entry.timer);
        entry.timer.reset();
    }
}

void QueryCore::on_timer(QueryId id) {
    QueryEntry* entry = find(id);
    if (entry == nullptr) {
        return;
    }
    entry->timer.reset();
    if (entry->observers > 0) {
        start_fetch(*entry);
    }
}

bool QueryCore::activate(QueryId id) {
    QueryEntry* entry = find(id);
    if (entry == nullptr || entry->pending_remove) {
        return false;
    }
    ++entry->observers;
    if (!entry->policy.enabled) {
        return true;
    }
    if (needs_fetch(*entry)) {
        start_fetch(*entry);
    } else {
        arm_timer(*entry);
    }
    return true;
}

bool QueryCore::deactivate(QueryId id) {
    QueryEntry* entry = find(id);
    if (entry == nullptr || entry->observers == 0) {
        return false;
    }
    if (--entry->observers == 0) {
        cancel_timer(*entry);
    }
    return true;
}

bool QueryCore::refetch(QueryId id) {
    QueryEntry* entry = find(id);
    return entry != nullptr && start_fetch(*entry);
}

bool QueryCore::set_enabled(QueryId id, bool enabled) {
    QueryEntry* entry = find(id);
    if (entry == nullptr) {
        return false;
    }
    entry->policy.enabled = enabled;
    if (!enabled) {
        cancel_timer(*entry);
    } else if (entry->observers > 0) {
        if (needs_fetch(*entry)) {
            start_fetch(*entry);
        } else {
            arm_timer(*entry);
        }
    }
    return true;
}

std::size_t QueryCore::invalidate(const QueryMatcher& matcher) {
    if (!matcher.valid()) {
        return 0;
    }
    std::size_t matched = 0;
    for (auto& entry : entries_) {
        if (!matcher.matches(entry->key) || entry->pending_remove) {
            continue;
        }
        ++matched;
        entry->invalidated = true;
        if (entry->observers > 0 && !entry->in_flight) {
            start_fetch(*entry);
        }
    }
    return matched;
}

runtime::DataKey QueryCore::key_of(QueryId id) const {
    const QueryEntry* entry = find(id);
    return entry != nullptr ? entry->key : runtime::DataKey{};
}

QueryStats QueryCore::stats() const {
    QueryStats out = stats_;
    out.queries = entries_.size();
    return out;
}

} // namespace detail

QueryClient::QueryClient(HttpService& http, runtime::DataStore& store, runtime::Clock& clock,
                         runtime::TimerQueue& timers)
    : http_(&http),
      core_(std::make_shared<detail::QueryCore>(http, store, clock, timers)) {}

QueryClient::~QueryClient() = default;

std::expected<QueryId, runtime::DataError> QueryClient::add_erased(Erased erased) {
    return core_->add(std::move(erased));
}

bool QueryClient::remove(QueryId id) {
    return core_->remove(id);
}
bool QueryClient::activate(QueryId id) {
    return core_->activate(id);
}
bool QueryClient::deactivate(QueryId id) {
    return core_->deactivate(id);
}
bool QueryClient::refetch(QueryId id) {
    return core_->refetch(id);
}
bool QueryClient::set_enabled(QueryId id, bool enabled) {
    return core_->set_enabled(id, enabled);
}
std::size_t QueryClient::invalidate(const QueryMatcher& matcher) {
    return core_->invalidate(matcher);
}
runtime::DataKey QueryClient::key_of(QueryId id) const {
    return core_->key_of(id);
}
QueryStats QueryClient::stats() const {
    return core_->stats();
}

std::expected<Mutation, runtime::DataError> QueryClient::make_mutation(MutationSpec spec) {
    for (const QueryMatcher& matcher : spec.invalidates) {
        if (!matcher.valid()) {
            return std::unexpected(runtime::DataError{
                "missing_scope",
                "an invalidation names a query type and a scope (ADR-075 section 3)"});
        }
    }
    return Mutation(*http_, std::move(spec),
                    [weak = std::weak_ptr<detail::QueryCore>(core_)](const QueryMatcher& matcher) {
                        if (auto core = weak.lock()) {
                            core->invalidate(matcher);
                        }
                    });
}

} // namespace tessera::appfw
