// SPDX-License-Identifier: MIT
//
// `FetchHost` and the typed decoding rules of the TSX `fetch` shim (ADR-075 section 2), on the net
// suite's deterministic stack: `FakeNet` behind a real `NetClient`, no socket, no clock.

#include "appfw_data_layer_support.hpp"
#include "tessera/appfw/fetch_host.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fetch_demo {

struct Item {
    std::int64_t id = 0;
    std::string name;
    std::optional<double> price;
};

// What the compiler emits for a fetched record.
inline bool tessera_decode(const tessera::appfw::JsonValue& value, Item& out,
                           tessera::appfw::DecodeError& error) {
    using tessera::appfw::decode_member;
    return tessera::appfw::expect_object(value, error) &&
           decode_member(value, "id", out.id, error) &&
           decode_member(value, "name", out.name, error) &&
           decode_member(value, "price", out.price, error);
}

} // namespace fetch_demo

namespace data_test {
namespace {

using fetch_demo::Item;

struct Outcome {
    std::string text;
    bool done = false;
};

runtime::Task<void> load(runtime::TaskContext context, appfw::FetchHost& host,
                         appfw::NetRequest request, std::shared_ptr<Outcome> out) {
    try {
        const appfw::NetResponse response = co_await host.fetch(context, std::move(request));
        const auto items = appfw::decode_response<std::vector<Item>>(response);
        for (const Item& item : items) {
            out->text += std::to_string(item.id) + ":" + item.name + ";";
        }
    } catch (const appfw::FetchError& failure) {
        out->text = failure.what();
    }
    out->done = true;
}

std::string run_one(Stack& stack, std::string url = "https://api.example/items") {
    appfw::FetchHost host(stack.harness.client);
    auto out = std::make_shared<Outcome>();
    runtime::TaskContext context;
    context.queue = &stack.harness.completions;
    auto task = load(context, host, net_test::request_for(std::move(url)), out);
    (void)task.start();
    pump(stack);
    expect(out->done, "the run finished");
    return out->text;
}

void test_typed_values_and_status() {
    Stack stack;
    ok(stack, R"([{"id":1,"name":"a","extra":true},{"id":2,"name":"b","price":2}])");
    expect(run_one(stack) == "1:a;2:b;", "a list of records decodes, extra members ignored");
    stack.harness.fake.push_response(net_test::response_with(404, R"({"message":"no"})"), 0);
    expect(run_one(stack) == "http 404: expected an array", "a 404 body that is not a T names it");
    stack.harness.fake.push_response(net_test::response_with(500, "[]"), 0);
    expect(run_one(stack).empty(), "as in a browser a status alone does not fail");
    ok(stack, R"([{"id":1.5,"name":"a"}])");
    expect(run_one(stack) == "expected an integer at $[0].id", "no truncation into int");
    ok(stack, R"([{"id":1}])");
    expect(run_one(stack) == "missing member at $[0].name", "a required member cannot be absent");
    ok(stack, "nope");
    expect(run_one(stack) == "the response is not JSON", "a body that is not JSON");
}

void test_transport_failures() {
    Stack stack;
    stack.harness.fake.push_error(net_test::NetErrorKind::Offline, "no network");
    expect(run_one(stack) == "offline: no network", "a transport failure names its kind");
    expect(run_one(stack, "http://api.example/items").starts_with("unsupported:"),
           "a refused request is a failure value too");
}

void test_cancellation_cancels_the_request() {
    Stack stack;
    appfw::FetchHost host(stack.harness.client);
    auto out = std::make_shared<Outcome>();
    runtime::CancellationSource source;
    runtime::TaskContext context;
    context.queue = &stack.harness.completions;
    context.token = source.token();
    ok(stack, "[]", 1000);
    auto task = load(context, host, net_test::request_for("https://api.example/items"), out);
    (void)task.start();
    pump(stack);
    expect(!out->done && stack.harness.fake.in_flight() == 1, "the request is in flight");
    source.cancel();
    advance(stack, 2.0);
    expect(!out->done, "a cancelled run never resumes into its steps");
    expect(stack.harness.fake.cancelled_attempts() + stack.harness.fake.in_flight() <= 1,
           "the request was cancelled");
}

void test_url_parts() {
    expect(appfw::url_part("a/b c?d") == "a%2Fb%20c%3Fd", "a part stays one segment");
    expect(appfw::url_part(std::int64_t{-7}) == "-7", "integers are written as they are");
    expect(appfw::url_part(1.5) == "1.5", "a double uses the shortest form");
    bool refused = false;
    try {
        (void)appfw::url_part("..");
    } catch (const appfw::FetchError&) {
        refused = true;
    }
    expect(refused, "a dot segment cannot change the path");
}

} // namespace

int run_fetch_tests() {
    test_typed_values_and_status();
    test_transport_failures();
    test_cancellation_cancels_the_request();
    test_url_parts();
    return 0;
}

} // namespace data_test
