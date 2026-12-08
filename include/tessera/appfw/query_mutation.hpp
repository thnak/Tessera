// SPDX-License-Identifier: MIT
//
// `Mutation`: the write side of the typed data layer (ADR-108, async-data-v1 section 4). One
// mutation is a separate async command with its own status and error, and a declared list of keys
// it invalidates on success:
//
//   * `mutate(request)` while a call is pending is refused (double submit is deduped), so a
//     non-idempotent POST is never sent twice by a double click;
//   * success is a 2xx response; `on_success` runs, then each declared matcher invalidates (an
//     observed query refetches; the order is the declaration order);
//   * a 4xx/5xx or a transport failure is `Error` with `http_<status>` or the NetErrorKind name,
//     `on_error` runs, nothing is invalidated;
//   * `reset()` and destruction cancel the request and bump the mutation epoch, so a late result
//     never overwrites newer state and no callback runs after the owner is gone.
//
// UI-thread object, like the client that creates it. Optimistic updates are not in this slice.
#pragma once

#include "tessera/appfw/http_service.hpp"
#include "tessera/appfw/net_types.hpp"
#include "tessera/appfw/query_types.hpp"
#include "tessera/runtime/data_store.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace tessera::appfw {

enum class MutationStatus : std::uint8_t { Idle, Pending, Success, Error };

struct MutationState {
    MutationStatus status = MutationStatus::Idle;
    std::optional<runtime::DataError> error;
    int http_status = 0;
    // Completed calls, success or error; cancelled ones do not count.
    std::uint64_t completed = 0;

    [[nodiscard]] bool pending() const noexcept {
        return status == MutationStatus::Pending;
    }
};

struct MutationSpec {
    std::function<void(const NetResponse&)> on_success;
    std::function<void(const runtime::DataError&)> on_error;
    std::vector<QueryMatcher> invalidates;
};

namespace detail {
struct MutationCore;
} // namespace detail

class Mutation {
public:
    Mutation() = default;
    ~Mutation();
    Mutation(Mutation&&) noexcept;
    Mutation& operator=(Mutation&&) noexcept;
    Mutation(const Mutation&) = delete;
    Mutation& operator=(const Mutation&) = delete;

    // False when a call is already pending, the mutation is empty or the service refused the
    // request (then the state is Error with the refusal, and no callback ran).
    bool mutate(NetRequest request);
    // Cancels a pending call and returns to Idle.
    void reset();
    [[nodiscard]] const MutationState& state() const noexcept;
    [[nodiscard]] explicit operator bool() const noexcept {
        return core_ != nullptr;
    }

private:
    friend class QueryClient;
    Mutation(HttpService& http, MutationSpec spec,
             std::function<void(const QueryMatcher&)> invalidate);

    std::shared_ptr<detail::MutationCore> core_;
};

} // namespace tessera::appfw
