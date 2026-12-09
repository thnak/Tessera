// SPDX-License-Identifier: MIT
//
// `MutationPort`: the `MutationProvider` of generated `useMutation` components over the typed
// data layer (ADR-115, ADR-108, docs/specs/query-v1.md section 3). A service that owns one
// registers each of its mutating methods with a request builder; the port keeps one `Mutation`
// per method, so double submit is deduped, a 4xx/5xx is a failure code and the declared matchers
// are invalidated on success, all by the layer that already does so.
//
//   port.add("saveItem", [](std::string_view args) { return build_request(args); },
//            spec_with_invalidates);
//   port.set_invalidation("loadItems", QueryMatcher{"items", "tenant-1", ""});
//
// `args` is the canonical argument key a generated component writes (`ResourceKey`); decoding it is
// the builder's job and a failed decode is reported as a failed mutation, never a send.
// UI-thread object. `done` runs once per call, possibly before `mutate` returns when the request is
// refused.
#pragma once

#include "tessera/appfw/net_types.hpp"
#include "tessera/appfw/query_client.hpp"
#include "tessera/appfw/query_mutation.hpp"
#include "tessera/appfw/query_types.hpp"
#include "tessera/runtime/data_store.hpp"

#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

class MutationPort {
public:
    using Done = std::function<void(bool ok, std::string_view error)>;
    using RequestBuilder = std::function<std::expected<NetRequest, std::string>(std::string_view)>;

    explicit MutationPort(QueryClient& client)
        : client_(&client) {}
    MutationPort(const MutationPort&) = delete;
    MutationPort& operator=(const MutationPort&) = delete;

    // Registers a mutating method. `spec.on_success`/`on_error` are owned by the port; the matchers
    // in `spec.invalidates` are invalidated on a 2xx. An error value for a matcher without a type
    // or scope, an empty method or a missing builder.
    [[nodiscard]] std::expected<void, runtime::DataError>
    add(std::string method, RequestBuilder build, MutationSpec spec = {});

    // The queries a read method publishes, for `invalidate(method)` (the `invalidates: [feed]` of
    // a component). The same method may name several matchers.
    void set_invalidation(std::string method, QueryMatcher matcher);

    // The `MutationProvider` / `InvalidatingProvider` members of
    // tessera/ui/pending/mutation_cell.hpp.
    void mutate(std::string_view method, std::string_view args, Done done);
    void invalidate(std::string_view method);

private:
    struct Entry {
        std::string method;
        RequestBuilder build;
        Mutation mutation;
        Done done;
    };
    struct Invalidation {
        std::string method;
        QueryMatcher matcher;
    };

    QueryClient* client_;
    std::vector<std::unique_ptr<Entry>> entries_;
    std::vector<Invalidation> invalidations_;
};

} // namespace tessera::appfw
