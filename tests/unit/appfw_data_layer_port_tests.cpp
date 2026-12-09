// SPDX-License-Identifier: MIT
//
// MutationPort (ADR-115): the provider a generated `useMutation` component calls. It maps a call
// to one Mutation per method, completes the callback once with a success or a failure code, dedupes
// a double submit and invalidates the declared queries through the client.

#include "appfw_data_layer_support.hpp"
#include "tessera/appfw/query_mutation_port.hpp"
#include "tessera/ui/pending/mutation_cell.hpp"

#include <string>

namespace data_test {
namespace {

appfw::NetRequest build_post(std::string_view args) {
    appfw::NetRequest request = net_test::request_for("https://api.example/items");
    request.method = appfw::HttpMethod::Post;
    request.body = std::string(args);
    request.has_body = true;
    return request;
}

struct Outcome {
    int calls = 0;
    bool ok = false;
    std::string error;
};

appfw::MutationPort::Done record(Outcome& outcome) {
    return [&outcome](bool ok, std::string_view error) {
        ++outcome.calls;
        outcome.ok = ok;
        outcome.error = std::string(error);
    };
}

void success_completes_once_and_invalidates_the_declared_query() {
    Stack stack;
    ok(stack, "1:a");
    auto id = stack.client.add(list_spec());
    stack.client.activate(*id);
    pump(stack);
    appfw::MutationPort port(stack.client);
    expect(port.add("saveItem",
                    [](std::string_view args) -> std::expected<appfw::NetRequest, std::string> {
                        return build_post(args);
                    })
               .has_value(),
           "a mutating method registers");
    port.set_invalidation("loadItems", appfw::QueryMatcher{"items", "tenant-1", ""});
    stack.harness.fake.push_response(net_test::response_with(201, "created"));
    ok(stack, "1:a,2:new");

    Outcome outcome;
    const std::size_t before = requests(stack);
    port.mutate("saveItem", "id=i1;", record(outcome));
    pump(stack);
    expect(outcome.calls == 1 && outcome.ok && outcome.error.empty(), "a 201 completes ok once");
    expect(requests(stack) > before && stack.harness.fake.received()[before].body == "id=i1;",
           "the builder saw the canonical argument key");
    const std::size_t after_mutation = requests(stack);
    port.invalidate("loadItems");
    pump(stack);
    expect(requests(stack) == after_mutation + 1 &&
               (*stack.store.get<ItemList>(items_key())).size() == 2,
           "invalidating the read method refetches the observed query");
}

void a_failure_reports_its_code_and_a_double_submit_is_refused() {
    Stack stack;
    appfw::MutationPort port(stack.client);
    (void)port.add("saveItem",
                   [](std::string_view args) -> std::expected<appfw::NetRequest, std::string> {
                       return build_post(args);
                   });
    stack.harness.fake.push_response(net_test::response_with(422, "invalid"), 100);
    Outcome first;
    Outcome second;
    port.mutate("saveItem", "a", record(first));
    pump(stack);
    port.mutate("saveItem", "b", record(second));
    expect(second.calls == 1 && !second.ok && second.error == "busy",
           "a call while one is pending is refused as busy");
    advance(stack, 1.0);
    expect(first.calls == 1 && !first.ok && first.error == "http_422",
           "a 422 completes as http_422");
    expect(requests(stack) == 1, "one request was sent");
}

void bad_arguments_and_unknown_methods_never_send() {
    Stack stack;
    appfw::MutationPort port(stack.client);
    (void)port.add("saveItem",
                   [](std::string_view) -> std::expected<appfw::NetRequest, std::string> {
                       return std::unexpected(std::string("bad"));
                   });
    Outcome bad;
    Outcome unknown;
    port.mutate("saveItem", "x", record(bad));
    port.mutate("nope", "x", record(unknown));
    expect(bad.error == "invalid_arguments" && unknown.error == "unknown_mutation" &&
               requests(stack) == 0,
           "neither call reached the network");
    expect(!port.add("", nullptr).has_value(), "an empty registration is an error value");
}

struct NoProvider {};

void the_cell_dedupes_drops_late_results_and_degrades_without_a_provider() {
    Stack stack;
    appfw::MutationPort port(stack.client);
    (void)port.add("saveItem",
                   [](std::string_view args) -> std::expected<appfw::NetRequest, std::string> {
                       return build_post(args);
                   });
    stack.harness.fake.push_response(net_test::response_with(200), 100);
    Outcome outcome;
    {
        tessera::ui::pending::MutationCell cell;
        const auto finish = [&outcome](bool ok, std::string_view error) {
            ++outcome.calls;
            outcome.ok = ok;
            outcome.error = std::string(error);
        };
        cell.start(port, "saveItem", "a", finish);
        expect(cell.in_flight(), "the cell is in flight after start");
        cell.start(port, "saveItem", "b", finish);
        pump(stack);
        expect(requests(stack) == 1, "a second start while in flight sends nothing");
        // Destroyed while in flight: the completion must not reach `outcome`.
    }
    advance(stack, 1.0);
    expect(outcome.calls == 0, "no callback after the cell is gone");

    NoProvider none;
    Outcome degraded;
    tessera::ui::pending::MutationCell cell;
    cell.start(none, "saveItem", "a", [&degraded](bool ok, std::string_view error) {
        ++degraded.calls;
        degraded.ok = ok;
        degraded.error = std::string(error);
    });
    expect(degraded.calls == 1 && !degraded.ok && degraded.error == "mutation_unavailable" &&
               !cell.in_flight(),
           "a service without mutate completes as mutation_unavailable");

    // reset() abandons a call in flight.
    stack.harness.fake.push_response(net_test::response_with(200), 100);
    Outcome abandoned;
    tessera::ui::pending::MutationCell resettable;
    resettable.start(port, "saveItem", "a",
                     [&abandoned](bool, std::string_view) { ++abandoned.calls; });
    resettable.reset();
    expect(!resettable.in_flight(), "reset returns the cell to idle");
    advance(stack, 1.0);
    expect(abandoned.calls == 0, "a late result after reset is dropped");
}

} // namespace

int run_port_tests() {
    success_completes_once_and_invalidates_the_declared_query();
    a_failure_reports_its_code_and_a_double_submit_is_refused();
    bad_arguments_and_unknown_methods_never_send();
    the_cell_dedupes_drops_late_results_and_degrades_without_a_provider();
    return net_test::g_failures;
}

} // namespace data_test
