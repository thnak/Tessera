// SPDX-License-Identifier: MIT
//
// The value types of the typed data layer (ADR-108, docs/specs/query-v1.md): a query's identity,
// its policy and the matcher a mutation uses to name the keys it invalidates. No transport and no
// store type appears here, so generated code and a test name them without pulling the client in.
#pragma once

#include "tessera/runtime/data_store.hpp"

#include <cstdint>
#include <string>

namespace tessera::appfw {

// A registered query. Zero is "none"; ids are never reused within one client.
struct QueryId {
    std::uint64_t value = 0;

    [[nodiscard]] explicit operator bool() const noexcept {
        return value != 0;
    }
    [[nodiscard]] friend constexpr bool operator==(QueryId, QueryId) = default;
};

// Per-query policy (async-data-v1 sections 2 and 3). All explicit, no hidden global behavior.
struct QueryPolicy {
    // A cached value younger than this is fresh: activation does not refetch it. 0 means "always
    // revalidate on activation" (stale-while-revalidate: the old value stays visible).
    double stale_time_seconds = 0.0;
    // Poll period while the query has an observer. 0 disables polling. The period is measured from
    // the end of one fetch to the start of the next, so a slow server never gets overlapping polls.
    double refetch_interval_seconds = 0.0;
    // False is react-query's `enabled`: nothing is fetched and no timer runs.
    bool enabled = true;
};

// Names the keys a mutation invalidates (async-data-v1 section 4: "exact list is declared"). `type`
// and `scope` are mandatory (ADR-075 section 3: a missing scope is a diagnostic, never a default);
// an empty `params_hash` matches every parameter set of that type in that scope.
struct QueryMatcher {
    std::string type;
    std::string scope;
    std::string params_hash;

    [[nodiscard]] bool valid() const noexcept {
        return !type.empty() && !scope.empty();
    }
    [[nodiscard]] bool matches(const runtime::DataKey& key) const noexcept {
        return key.type == type && key.scope == scope &&
               (params_hash.empty() || key.params_hash == params_hash);
    }
};

} // namespace tessera::appfw
