// SPDX-License-Identifier: MIT
//
// Fixtures for the typed data layer suite (ADR-108, docs/specs/query-v1.md). The deterministic
// stack is the net suite's: `ManualClock`, `FakeNet` behind a real `NetClient`, a hand-driven
// `TimerQueue` and `CompletionQueue`. A `DataStore` is added on the same queue and clock, so a
// poll interval, a stale time and a cancelled request are all driven by `advance`, never by a
// sleep.
#pragma once

#include "appfw_net_test_support.hpp"
#include "tessera/appfw/query_client.hpp"
#include "tessera/runtime/data_store.hpp"

#include <algorithm>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace data_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
using net_test::expect;

struct Item {
    int id = 0;
    std::string name;

    [[nodiscard]] bool operator==(const Item&) const = default;
};

using ItemList = std::vector<Item>;

// Test wire format: "1:a,2:b" is a list of records, "null" is no list. A real project uses the
// generated JSON decoder; the layer only sees a function from response to value.
inline std::expected<ItemList, runtime::DataError> decode_list(const appfw::NetResponse& response) {
    ItemList out;
    if (response.body == "bad") {
        return std::unexpected(runtime::DataError{"decode", "not a list"});
    }
    std::size_t pos = 0;
    while (pos < response.body.size()) {
        const std::size_t end = std::min(response.body.find(',', pos), response.body.size());
        const std::string part = response.body.substr(pos, end - pos);
        const std::size_t colon = part.find(':');
        out.push_back(Item{std::stoi(part.substr(0, colon)), part.substr(colon + 1)});
        pos = end + 1;
    }
    return out;
}

inline std::expected<std::optional<Item>, runtime::DataError>
decode_nullable(const appfw::NetResponse& response) {
    if (response.body == "null") {
        return std::optional<Item>{};
    }
    auto list = decode_list(response);
    if (!list.has_value()) {
        return std::unexpected(list.error());
    }
    return std::optional<Item>(list->front());
}

struct Stack {
    Stack()
        : store(harness.completions, harness.clock, 16),
          client(harness.client, store, harness.clock, harness.timers) {}

    net_test::Harness harness;
    runtime::DataStore store;
    appfw::QueryClient client;
};

inline runtime::DataKey items_key(std::string params = "all") {
    return runtime::DataKey{"items", "tenant-1", "", "", std::move(params)};
}

inline appfw::QuerySpec<ItemList> list_spec(runtime::DataKey key = items_key(),
                                            appfw::QueryPolicy policy = {}) {
    appfw::QuerySpec<ItemList> spec;
    spec.key = std::move(key);
    spec.request = [] { return net_test::request_for("https://api.example/items"); };
    spec.decode = decode_list;
    spec.policy = policy;
    return spec;
}

inline std::size_t advance(Stack& stack, double seconds) {
    return net_test::advance(stack.harness, seconds);
}
inline std::size_t pump(Stack& stack) {
    return net_test::pump(stack.harness);
}
inline void ok(Stack& stack, std::string body, std::uint32_t delay_ms = 0) {
    stack.harness.fake.push_response(net_test::response_with(200, std::move(body)), delay_ms);
}
inline std::size_t requests(const Stack& stack) {
    return stack.harness.fake.received().size();
}

} // namespace data_test
