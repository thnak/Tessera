// SPDX-License-Identifier: MIT
//
// The TSX `fetch` shim end to end (ADR-075, issue #1525). `Items.g.hpp` is generated at build time
// (codegen_fetch_tsx_emit) and mounted over a `TestApp` with a `FetchHost` on a hand-resolved
// `HttpService`: no socket, no clock. It checks the request the TSX spells, that a decoded list
// reaches state through a setter, that a bad body and a transport failure reach `.catch` as text,
// and that unmount cancels the request in flight.

#include "Items.hpp"
#include "Pair.hpp"
#include "Ping.hpp"
#include "tessera/appfw/fetch_host.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace appfw = tessera::appfw;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_text(const std::string& actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << " (expected \"" << expected
                                << "\", got \"" << actual << "\")\n";
        ++failures;
    }
}

// Requests wait until the test answers them, on the test's own (the drain) thread.
class HandHttp final : public appfw::HttpService {
public:
    struct Call {
        appfw::NetRequest request;
        Callback done;
        bool cancelled = false;
    };

    static tessera::runtime::Task<appfw::NetResult> unused(tessera::runtime::TaskContext) {
        co_return std::unexpected(appfw::NetError{appfw::NetErrorKind::Other, "unused", 0});
    }
    tessera::runtime::Task<appfw::NetResult> send(appfw::NetRequest,
                                                  tessera::runtime::CancellationToken) override {
        return unused({}); // the shim submits; `send` is never started
    }
    std::expected<appfw::NetTicket, appfw::NetError> submit(appfw::NetRequest request,
                                                            tessera::runtime::CancellationToken,
                                                            Callback on_done) override {
        calls.push_back({std::move(request), std::move(on_done), false});
        return appfw::NetTicket{calls.size()};
    }
    bool cancel(appfw::NetTicket ticket) override {
        calls[ticket.value - 1].cancelled = true;
        return true;
    }
    void answer(std::size_t index, int status, std::string body) {
        appfw::NetResponse response;
        response.status = status;
        response.body = std::move(body);
        calls[index].done(std::move(response));
    }

    std::vector<Call> calls;
};

std::string text_at(const tessera::ui::Node& root, std::size_t index) {
    const tessera::ui::Node& view = *root.children().front();
    const auto& children = view.children();
    if (index >= children.size() || !children[index]->paint_data().has_value()) {
        return "<none>";
    }
    return children[index]->paint_data()->text;
}

struct Rig {
    tessera::testing::TestApp app;
    HandHttp http;
    appfw::FetchHost host{http};

    Rig() {
        check(app.provide<appfw::FetchHost>(host).has_value(), "the fetch host is provided");
        check(app.prepare().has_value(), "the registry freezes");
    }
};

void click(tessera::ui::Node& root) {
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    check(root.children().front()->run_event_bindings(event) == 1, "the View has a click binding");
}

void test_requirements() {
    bool fetch = false;
    for (const auto& service : demo::Items::required_services()) {
        fetch = fetch || service.id == appfw::FetchHost::kServiceId;
    }
    check(fetch, "the component requires the fetch host");
}

void test_decoded_list_and_post() {
    Rig rig;
    demo::Items items;
    items.set_folder("a b/c");
    rig.app.mount(items, *rig.app.services());
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "loading", "the run started");
    check(rig.http.calls.size() == 1, "one request was submitted");
    if (rig.http.calls.size() != 1) {
        return;
    }
    const appfw::NetRequest& get = rig.http.calls[0].request;
    check_text(get.url, "https://api.example/folders/a%20b%2Fc/items", "the prop is encoded");
    check(get.method == appfw::HttpMethod::Get && !get.has_body &&
              appfw::find_header(get.headers, "accept") != nullptr,
          "the init's header is sent");
    rig.http.answer(0, 200, R"([{"id":1,"name":"x","note":null},{"id":2,"name":"y"}])");
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 0), "2", "the decoded list reached state");
    check_text(text_at(rig.app.root(), 1), "ok", "the next step ran");

    click(rig.app.root());
    rig.app.pump_ticks(1);
    check(rig.http.calls.size() == 2, "the click submitted a POST");
    if (rig.http.calls.size() != 2) {
        return;
    }
    const appfw::NetRequest& post = rig.http.calls[1].request;
    check(post.method == appfw::HttpMethod::Post && post.has_body && post.body == "new",
          "the body is the state value");
    click(rig.app.root());
    rig.app.pump_ticks(1);
    check(rig.http.calls.size() == 2, "a POST in flight is not started again");
    rig.http.answer(1, 201, "created");
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "created", "`text()` delivers the body");
    items.unmount();
}

void test_failures_reach_catch() {
    Rig rig;
    demo::Items items;
    items.set_folder("f");
    rig.app.mount(items, *rig.app.services());
    rig.app.pump_ticks(1);
    check(rig.http.calls.size() == 1, "one request was submitted");
    if (rig.http.calls.size() != 1) {
        return;
    }
    rig.http.answer(0, 404, R"({"message":"no"})");
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "http 404: expected an array", "the catch gets it");
    click(rig.app.root());
    rig.app.pump_ticks(1);
    if (rig.http.calls.size() != 2) {
        check(false, "the click submitted");
        return;
    }
    rig.http.calls[1].done(
        std::unexpected(appfw::NetError{appfw::NetErrorKind::Offline, "no network", 0}));
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "offline: no network", "a transport failure too");
    check(rig.app.async_effect_host().failures() == 0, "a caught failure is not reported");
    items.unmount();
}

void test_unmount_cancels_the_request() {
    Rig rig;
    demo::Items items;
    items.set_folder("f");
    rig.app.mount(items, *rig.app.services());
    rig.app.pump_ticks(1);
    check(rig.http.calls.size() == 1, "one request was submitted");
    items.unmount();
    rig.app.pump_ticks(1);
    check(rig.http.calls.size() == 1 && rig.http.calls[0].cancelled,
          "unmount cancels the request in flight");
    check(rig.app.async_scope().live() == 0, "nothing is left running");
}

// `await fetch(...)` in an async handler: one request per step, the typed list reaches state, and a
// failed step goes to the `catch`.
void test_await_fetch_in_a_handler() {
    Rig rig;
    demo::Items items;
    items.set_folder("f");
    rig.app.mount(items, *rig.app.services());
    rig.app.pump_ticks(1);
    tessera::ui::Node& go = *rig.app.root().children().front()->children()[2];
    const auto press = [&go] {
        tessera::ui::Event event;
        event.type = tessera::ui::EventType::Click;
        check(go.run_event_bindings(event) == 1, "the inner View has a click binding");
    };
    press();
    rig.app.pump_ticks(1);
    check(rig.http.calls.size() == 2, "the handler submitted its first request");
    if (rig.http.calls.size() != 2) {
        return;
    }
    rig.http.answer(1, 200, R"([{"id":7,"name":"seven"}])");
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 0), "1", "the awaited list reached state");
    check(rig.http.calls.size() == 3, "the second request follows the first");
    if (rig.http.calls.size() != 3) {
        return;
    }
    rig.http.answer(2, 200, "ok");
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "awaited", "the step after the POST ran");
    press();
    rig.app.pump_ticks(1);
    if (rig.http.calls.size() != 4) {
        check(false, "a finished handler starts again");
        return;
    }
    rig.http.answer(3, 200, "not json");
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 1), "the response is not JSON", "the catch gets the text");
    items.unmount();
}

void test_await_fetch_in_an_effect() {
    Rig rig;
    demo::Ping ping;
    rig.app.mount(ping, *rig.app.services());
    rig.app.pump_ticks(1);
    check(rig.http.calls.size() == 1, "the effect submitted its request");
    if (rig.http.calls.size() != 1) {
        return;
    }
    rig.http.answer(0, 200, "pong");
    rig.app.pump_ticks(1);
    check_text(text_at(rig.app.root(), 0), "pong", "the awaited text reached state");
    ping.unmount();
}

// A join of two `fetch` calls: both are in flight together, the tuple reaches the setters, and one
// failure takes the whole step to the `catch`.
void test_fetch_join() {
    Rig rig;
    demo::Pair pair;
    rig.app.mount(pair, *rig.app.services());
    rig.app.pump_ticks(1);
    click(rig.app.root());
    rig.app.pump_ticks(2);
    check(rig.http.calls.size() == 2, "both requests are submitted together");
    if (rig.http.calls.size() != 2) {
        return;
    }
    rig.http.answer(1, 200, "hello");
    rig.http.answer(0, 200, R"(["a","b","c"])");
    rig.app.pump_ticks(3);
    check_text(text_at(rig.app.root(), 0), "3", "the decoded member reached state");
    check_text(text_at(rig.app.root(), 1), "hello", "the text member reached state");
    click(rig.app.root());
    rig.app.pump_ticks(2);
    if (rig.http.calls.size() != 4) {
        check(false, "a finished join starts again");
        return;
    }
    rig.http.calls[2].done(
        std::unexpected(appfw::NetError{appfw::NetErrorKind::Offline, "no network", 0}));
    rig.http.answer(3, 200, "late");
    rig.app.pump_ticks(3);
    check_text(text_at(rig.app.root(), 1), "offline: no network", "the first failure is caught");
    pair.unmount();
}

} // namespace

int main() {
    test_requirements();
    test_decoded_list_and_post();
    test_failures_reach_catch();
    test_unmount_cancels_the_request();
    test_await_fetch_in_a_handler();
    test_await_fetch_in_an_effect();
    test_fetch_join();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen fetch tsx runtime tests passed\n";
    return 0;
}
