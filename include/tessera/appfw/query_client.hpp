// SPDX-License-Identifier: MIT
//
// `QueryClient`: the typed read layer of ADR-108 / ADR-075 section 3, over the one `HttpService`
// and the one `runtime::DataStore` (no second cache). A query is a keyed, typed, cached read:
//
//   * its value is any `T` the caller's decoder produces: a scalar, a record, a
//     `std::vector<Record>` (list of records) or a `std::optional<Record>` (nullable data). The
//     store keeps it as an immutable `shared_ptr<const T>`, so a UI that renders it never copies;
//   * the fetch goes through `HttpService::submit` with the store's fetch token, so a push or a
//     newer fetch cancels the request and a superseded response never overwrites newer data;
//   * a 4xx/5xx is a failed fetch carrying `http_<status>`, a transport failure carries the
//     `NetErrorKind` name, a decoder rejection carries the decoder's code; the previous value
//     stays published in every failure case (Refreshing keeps data, Error may keep it);
//   * `activate`/`deactivate` are mount/unmount: a query without an observer never polls;
//   * a polling query re-arms a `TimerQueue` one-shot after each fetch settles, so an idle app
//     parks until the deadline and a slow server never sees overlapping polls.
//
// UI-thread object: every call, and every callback it makes, runs on the thread that drains the
// completion queue. It never blocks, never sleeps and reads time only from the injected clock.
// Mutations (query_mutation.hpp) are created here so their invalidation reaches this client.
#pragma once

#include "tessera/appfw/http_service.hpp"
#include "tessera/appfw/net_types.hpp"
#include "tessera/appfw/query_mutation.hpp"
#include "tessera/appfw/query_types.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/data_store.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <utility>

namespace tessera::appfw {

namespace detail {
class QueryCore;
} // namespace detail

template<typename T> struct QuerySpec {
    runtime::DataKey key;
    // Built per fetch, so a changing token or parameter is read at fetch time.
    std::function<NetRequest()> request;
    // Turns a 2xx response into the published value, or a typed error. Generated per record type.
    std::function<std::expected<T, runtime::DataError>(const NetResponse&)> decode;
    QueryPolicy policy;
};

struct QueryStats {
    std::uint64_t fetches_started = 0;
    std::uint64_t fetches_deduped = 0; // a fetch requested while one was in flight
    std::uint64_t fetches_succeeded = 0;
    std::uint64_t fetches_failed = 0;
    std::uint64_t timer_refusals = 0; // the timer queue was full: the poll did not re-arm
    std::size_t in_flight = 0;
    std::size_t queries = 0;
};

class QueryClient {
public:
    // All four are borrowed and must outlive the client.
    QueryClient(HttpService& http, runtime::DataStore& store, runtime::Clock& clock,
                runtime::TimerQueue& timers);
    ~QueryClient();

    QueryClient(const QueryClient&) = delete;
    QueryClient& operator=(const QueryClient&) = delete;

    // Registers a query. The same key twice returns the same id (the first spec wins) and counts a
    // reference, so two components that read one key share one fetch. An empty type or scope, or a
    // missing request/decode, is an error value.
    template<typename T>
    [[nodiscard]] std::expected<QueryId, runtime::DataError> add(QuerySpec<T> spec) {
        if (!spec.decode) {
            return std::unexpected(runtime::DataError{"invalid_query", "query has no decoder"});
        }
        Erased erased;
        erased.key = std::move(spec.key);
        erased.request = std::move(spec.request);
        erased.policy = spec.policy;
        erased.settle = [decode = std::move(spec.decode)](runtime::FetchHandle& handle,
                                                          const NetResponse& response) {
            auto value = decode(response);
            if (!value.has_value()) {
                handle.fail(std::move(value.error()));
                return false;
            }
            return handle.resolve(std::make_shared<const T>(std::move(*value)));
        };
        return add_erased(std::move(erased));
    }

    // Drops one reference; the last one removes the query and cancels its request.
    bool remove(QueryId id);

    // Mount/unmount. The first observer fetches when the value is absent, failed, invalidated or
    // older than `stale_time`, and starts polling when the policy asks for it.
    bool activate(QueryId id);
    bool deactivate(QueryId id);
    // The explicit `refetch`: ignores staleness, still deduped while a fetch is in flight.
    bool refetch(QueryId id);
    bool set_enabled(QueryId id, bool enabled);

    // Marks every matching query stale. An observed one refetches now; an unobserved one refetches
    // on its next activation. Returns how many queries matched.
    std::size_t invalidate(const QueryMatcher& matcher);

    // The key a query publishes under, to read it back from the store. Empty key for an unknown id.
    [[nodiscard]] runtime::DataKey key_of(QueryId id) const;
    [[nodiscard]] QueryStats stats() const;

    // A mutation whose success invalidates `spec.invalidates` on this client. An error value when a
    // matcher has no type or no scope.
    [[nodiscard]] std::expected<Mutation, runtime::DataError> make_mutation(MutationSpec spec);

private:
    struct Erased {
        runtime::DataKey key;
        std::function<NetRequest()> request;
        std::function<bool(runtime::FetchHandle&, const NetResponse&)> settle;
        QueryPolicy policy;
    };
    friend class detail::QueryCore;

    [[nodiscard]] std::expected<QueryId, runtime::DataError> add_erased(Erased erased);

    HttpService* http_;
    std::shared_ptr<detail::QueryCore> core_;
};

} // namespace tessera::appfw
