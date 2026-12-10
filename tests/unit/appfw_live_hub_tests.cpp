// SPDX-License-Identifier: MIT
//
// LiveService::publish, the TSX-facing LiveHub cells over a real LiveService (reconnect state,
// keyed topic cells, invalidation request, refusals as the error cell), the FakeLiveHub double and
// LiveTypedTopic<T> (ADR-114). All on FakeLiveTransport and the data-layer suite's deterministic
// stack.

#include "appfw_live_support.hpp"
#include "tessera/appfw/live_hub.hpp"
#include "tessera/appfw/live_hub_fake.hpp"
#include "tessera/appfw/live_typed.hpp"

#include <optional>
#include <string>

namespace live_test {
namespace {

using appfw::LiveStatus;

constexpr const char* kOrder1 = R"({"topic":"orders","data":{"id":1}})";

void publish_is_gated_by_the_connection() {
    Live live;
    auto refused = live.service.publish("orders", "{}");
    expect(!refused.has_value() && refused.error().code == "not_connected",
           "publish before the connection is usable is an error value");
    live.connect();
    expect(live.service.publish("orders", R"({"id":7})").has_value(), "publish when connected");
    expect(live.transport.sent().back() == R"({"op":"publish","topic":"orders","data":{"id":7}})",
           "the frame is on the wire");
    expect(live.service.publish("orders", "nope").error().code == "invalid_payload",
           "a payload that is not JSON is refused");
    expect(live.service.publish("", "{}").error().code == "invalid_topic", "an empty topic");
    const auto& stats = live.service.stats();
    expect(stats.published == 1 && stats.publish_refused == 2,
           "published and refused are counted (an empty topic is not a refusal of the link)");
}

void failures_cell_follows_the_backoff() {
    Live live;
    live.service.start();
    live.transport.open();
    live.flush();
    expect(live.service.failures().get() == 0, "no failures while connected");
    live.transport.drop();
    live.flush();
    expect(live.service.failures().get() == 1, "a dropped connection is one failure");
    live.advance(0.5);
    live.transport.drop();
    live.flush();
    expect(live.service.failures().get() == 2, "a failed attempt grows it");
    live.advance(1.0);
    live.transport.open();
    live.flush();
    expect(live.service.failures().get() == 0, "a usable connection clears it");
}

void hub_cells_follow_status_and_failures() {
    Live live;
    appfw::LiveServiceHub hub(live.service, live.scheduler);
    expect(hub.status().get() == "idle" && !hub.connected().get() && hub.failures().get() == 0,
           "the cells start from the service state");
    hub.connect();
    live.flush();
    expect(hub.status().get() == "connecting", "connect starts the service");
    live.transport.open();
    live.flush();
    expect(hub.status().get() == "connected" && hub.connected().get(), "connected cell");
    live.transport.drop();
    live.flush();
    expect(hub.status().get() == "reconnecting" && !hub.connected().get() &&
               hub.failures().get() == 1,
           "reconnect state is a status string and a failure count");
    // Three failures reach the polling fallback (the default), which shows as a status.
    live.advance(0.5);
    live.transport.drop();
    live.flush();
    live.advance(1.0);
    live.transport.drop();
    live.flush();
    expect(hub.status().get() == "polling" && hub.failures().get() == 3, "polling status");
    expect(hub.polling_reason().get() == "dropped",
           "a connection that worked then failed is dropped");
    hub.disconnect();
    live.flush();
    expect(hub.status().get() == "closed" && hub.polling_reason().get().empty(),
           "disconnect closes the service and clears the polling reason");
}

void hub_topic_cells_carry_the_latest_payload() {
    Live live;
    live.connect();
    appfw::LiveServiceHub hub(live.service, live.scheduler);
    auto& payload = hub.topic("orders");
    auto& count = hub.count("orders");
    expect(&payload == &hub.topic("orders"), "one key is one cell");
    expect(payload.get().empty() && count.get() == 0, "empty before the first message");
    expect(live.transport.sent().back() == R"({"op":"subscribe","topic":"orders"})",
           "the first use of a key subscribes on the wire");
    live.transport.frame(kOrder1);
    live.transport.frame(R"({"topic":"orders","data":{"id":2}})");
    live.flush();
    expect(payload.get() == R"({"id":2})" && count.get() == 2, "latest payload and running count");
    expect(&hub.topic("other") != &payload, "another key is another cell");
    expect(hub.error().get().empty(), "no error so far");
    (void)hub.topic("");
    expect(hub.error().get() == "invalid_topic", "an empty key is the error cell");
}

void hub_late_cell_sees_the_message_already_received() {
    Live live;
    live.connect();
    auto held = live.service.subscribe("orders"); // an app-level reference keeps the topic alive
    live.transport.frame(kOrder1);
    live.flush();
    appfw::LiveServiceHub hub(live.service, live.scheduler);
    expect(hub.topic("orders").get() == R"({"id":1})" && hub.count("orders").get() == 1,
           "a cell created after a message starts from it");
    (void)held;
}

void hub_publish_and_invalidate_report_through_the_error_cell() {
    Live live;
    appfw::LiveServiceHub hub(live.service, live.scheduler);
    hub.publish("orders", "{}");
    expect(hub.error().get() == "not_connected", "publish while down");
    hub.connect();
    live.transport.open();
    live.flush();
    hub.publish("orders", R"({"id":3})");
    expect(hub.error().get().empty() && live.service.stats().published == 1,
           "an accepted publish clears the error");
    hub.publish("orders", "not json");
    expect(hub.error().get() == "invalid_payload", "bad payload");
    hub.invalidate_on("orders", "items", "");
    expect(hub.error().get() == "missing_scope", "a matcher without a scope");
    hub.invalidate_on("orders", "items", "tenant-1");
    expect(hub.error().get().empty(), "a valid matcher");
    live.transport.frame(kOrder1);
    live.flush();
    expect(live.service.stats().invalidations == 1, "the message invalidated the mapped queries");
}

void hub_destruction_releases_its_topics() {
    Live live;
    live.connect();
    {
        appfw::LiveServiceHub hub(live.service, live.scheduler);
        (void)hub.topic("orders");
    }
    expect(live.transport.sent().back() == R"({"op":"unsubscribe","topic":"orders"})",
           "the hub's topic reference is released with it");
    live.transport.frame(kOrder1);
    live.flush();
    expect(live.service.stats().messages == 0, "an unreferenced topic drops messages");
}

void fake_hub_is_driven_by_the_test() {
    ui::UpdateScheduler scheduler;
    appfw::FakeLiveHub fake(scheduler);
    fake.publish("t", "{}");
    expect(fake.error().get() == "not_connected" && fake.published().empty(),
           "the fake refuses while not connected");
    fake.set_status("connected");
    fake.publish("t", "1");
    fake.deliver("t", "5");
    fake.deliver("t", "6");
    fake.invalidate_on("t", "items", "s");
    expect(fake.connected().get() && fake.published().size() == 1 &&
               fake.published()[0] == appfw::FakeLiveHub::Published{"t", "1"},
           "the fake records what the component published");
    expect(fake.topic("t").get() == "6" && fake.count("t").get() == 2,
           "deliver advances the cells");
    expect(fake.invalidations().size() == 1, "invalidations are recorded");
}

struct Order {
    int id = 0;
    std::string name;
    bool operator==(const Order&) const = default;
};

std::optional<Order> decode_order(std::string_view json) {
    // A deliberately tiny decoder: an app generates or writes its own.
    const std::string text(json);
    const auto id = text.find("\"id\":");
    const auto name = text.find("\"name\":\"");
    if (id == std::string::npos || name == std::string::npos) {
        return std::nullopt;
    }
    Order order;
    order.id = std::stoi(text.substr(id + 5));
    const auto begin = name + 8;
    order.name = text.substr(begin, text.find('"', begin) - begin);
    return order;
}

void typed_topic_decodes_and_encodes() {
    Live live;
    live.connect();
    appfw::LiveTypedTopic<Order> orders(
        live.service, live.scheduler, "orders", decode_order, [](const Order& order) {
            return "{\"id\":" + std::to_string(order.id) + ",\"name\":\"" + order.name + "\"}";
        });
    expect(!orders.latest().get().has_value(), "absent before the first message");
    live.transport.frame(R"({"topic":"orders","data":{"id":4,"name":"ann"}})");
    live.flush();
    expect(orders.latest().get() == Order{4, "ann"}, "a typed value after a message");
    live.transport.frame(R"({"topic":"orders","data":{"nope":1}})");
    live.flush();
    expect(orders.latest().get() == Order{4, "ann"} && orders.decode_failures() == 1,
           "a payload the decoder rejects keeps the value and is counted");
    expect(orders.publish(Order{9, "bo"}).has_value() &&
               live.transport.sent().back() ==
                   R"({"op":"publish","topic":"orders","data":{"id":9,"name":"bo"}})",
           "publish encodes with the app's encoder");
}

} // namespace

int run_hub_tests() {
    publish_is_gated_by_the_connection();
    failures_cell_follows_the_backoff();
    hub_cells_follow_status_and_failures();
    hub_topic_cells_carry_the_latest_payload();
    hub_late_cell_sees_the_message_already_received();
    hub_publish_and_invalidate_report_through_the_error_cell();
    hub_destruction_releases_its_topics();
    fake_hub_is_driven_by_the_test();
    typed_topic_decodes_and_encodes();
    return net_test::g_failures;
}

} // namespace live_test
