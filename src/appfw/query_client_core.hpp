// SPDX-License-Identifier: MIT
//
// The query client's implementation (docs/specs/query-v1.md section 3). Kept out of the public
// header so it carries no store or timer detail. Shared with in-flight callbacks through weak
// pointers: a destroyed client drops late completions instead of dangling.
#pragma once

#include "tessera/appfw/query_client.hpp"

#include <memory>
#include <optional>
#include <vector>

namespace tessera::appfw::detail {

struct QueryEntry {
    QueryId id;
    runtime::DataKey key;
    std::function<NetRequest()> request;
    std::function<bool(runtime::FetchHandle&, const NetResponse&)> settle;
    QueryPolicy policy;
    std::uint32_t refs = 1;
    std::uint32_t observers = 0;
    bool in_flight = false;
    bool invalidated = false;
    bool pending_remove = false;
    NetTicket ticket;
    runtime::FetchHandle handle;
    std::optional<runtime::TimerId> timer;
};

class QueryCore : public std::enable_shared_from_this<QueryCore> {
public:
    QueryCore(HttpService& http, runtime::DataStore& store, runtime::Clock& clock,
              runtime::TimerQueue& timers);
    ~QueryCore();

    QueryCore(const QueryCore&) = delete;
    QueryCore& operator=(const QueryCore&) = delete;

    std::expected<QueryId, runtime::DataError> add(QueryClient::Erased erased);
    bool remove(QueryId id);
    bool activate(QueryId id);
    bool deactivate(QueryId id);
    bool refetch(QueryId id);
    bool set_enabled(QueryId id, bool enabled);
    std::size_t invalidate(const QueryMatcher& matcher);
    runtime::DataKey key_of(QueryId id) const;
    QueryStats stats() const;

private:
    QueryEntry* find(QueryId id);
    const QueryEntry* find(QueryId id) const;
    bool needs_fetch(const QueryEntry& entry) const;
    bool start_fetch(QueryEntry& entry);
    void on_result(QueryId id, NetResult result);
    void arm_timer(QueryEntry& entry);
    void cancel_timer(QueryEntry& entry);
    void on_timer(QueryId id);
    void erase(QueryId id);

    HttpService* http_;
    runtime::DataStore* store_;
    runtime::Clock* clock_;
    runtime::TimerQueue* timers_;
    std::vector<std::unique_ptr<QueryEntry>> entries_;
    std::uint64_t next_id_ = 1;
    QueryStats stats_;
};

} // namespace tessera::appfw::detail
