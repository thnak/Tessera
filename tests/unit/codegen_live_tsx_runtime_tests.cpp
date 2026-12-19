// SPDX-License-Identifier: MIT
//
// The live connection from TSX, end to end under TestApp (ADR-114, issue #1535). Orders.g.hpp and
// Feed.g.hpp are generated at build time (codegen_live_tsx_emit) from components that read the
// built-in LiveHub and an app-declared typed topic service. Here a real LiveService runs on
// TestApp's clock and timer queue over a FakeLiveTransport, so reconnect backoff, polling and
// resync are the real machine and the only fake is the socket. Checked: the status and reconnect
// cells render, a message repaints once, a handler publishes, a refused publish shows in the error
// cell, a typed topic reads by field and publishes through its encoder, and unmount releases every
// subscription.

#include "Feed.hpp"
#include "LiveFeedPage.hpp"
#include "Orders.hpp"
#include "demo/order_feed.hpp"
#include "tessera/appfw/live_codec.hpp"
#include "tessera/appfw/live_fake.hpp"
#include "tessera/appfw/live_hub.hpp"
#include "tessera/appfw/live_hub_fake.hpp"
#include "tessera/appfw/live_service.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/test_app.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>
#include <string_view>

namespace {

namespace appfw = tessera::appfw;
namespace testing = tessera::testing;

int failures = 0;

// The inline declaration `name` of a node ("" when absent).
std::string inline_of(const tessera::ui::Node& node, std::string_view name) {
    for (const auto& declaration : node.inline_style()) {
        if (declaration.name() == name) {
            return declaration.is_typed()
                       ? tessera::ui::style::inline_value_text(declaration.typed())
                       : std::string(declaration.value());
        }
    }
    return {};
}

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string text_of(const tessera::ui::Node& view, std::size_t index) {
    const auto& children = view.children();
    if (index >= children.size() || !children[index]->paint_data().has_value()) {
        return "<none>";
    }
    return children[index]->paint_data()->text;
}

} // namespace

int main() {
    testing::TestApp app;
    appfw::FakeLiveTransport transport;
    appfw::LiveConfig config;
    config.endpoint.url = "wss://live.example/hub";
    appfw::LiveService live(transport, appfw::make_envelope_codec(), app.clock(), app.timers(),
                            app.scheduler(), config);
    appfw::LiveServiceHub hub(live, app.scheduler());
    demo::LiveOrderFeed feed(live, app.scheduler());
    check(app.provide<appfw::LiveHub>(hub).has_value(), "the hub is provided");
    check(app.provide<demo::OrderFeed>(feed).has_value(), "the typed feed is provided");
    check(app.prepare().has_value(), "the registry freezes");

    demo::Orders orders;
    demo::Feed feed_view;
    app.mount(orders, *app.services());
    app.mount(feed_view, *app.services());
    const tessera::ui::Node& orders_view = *app.root().children()[0];
    const tessera::ui::Node& feed_node = *app.root().children()[1];

    check(text_of(orders_view, 0) == "idle" && text_of(orders_view, 1) == "off" &&
              text_of(orders_view, 2) == "0 tries",
          "before connect: idle, off, zero tries");
    check(text_of(feed_node, 0) == "none", "no typed message yet");

    hub.connect();
    app.pump_ticks(1);
    check(text_of(orders_view, 0) == "connecting", "connecting renders");
    transport.open();
    app.pump_ticks(2);
    check(text_of(orders_view, 0) == "connected" && text_of(orders_view, 1) == "on",
          "connected renders through the status and connected cells");

    transport.frame(R"({"topic":"orders","data":{"id":4,"name":"ann"}})");
    app.pump_ticks(2);
    check(text_of(orders_view, 3) == R"({"id":4,"name":"ann"})" &&
              text_of(orders_view, 4) == "1 seen",
          "a message repaints the payload and the count");
    check(text_of(feed_node, 0) == "ann" && text_of(feed_node, 1) == "4",
          "the typed topic reads by field");

    // The reconnect state is data, driven by the real backoff on TestApp's clock.
    transport.drop();
    app.pump_ticks(2);
    check(text_of(orders_view, 0) == "reconnecting" && text_of(orders_view, 1) == "off" &&
              text_of(orders_view, 2) == "1 tries",
          "a dropped link shows reconnecting and one failure");
    app.advance(0.6);
    check(transport.connecting(), "the backoff timer reconnected on the app's clock");
    transport.open();
    app.pump_ticks(2);
    check(text_of(orders_view, 0) == "connected" && text_of(orders_view, 2) == "0 tries",
          "a usable connection clears the failure count");

    // Refused publish: not connected shows in the error cell, with nothing on the wire.
    transport.drop();
    app.pump_ticks(2);
    const std::size_t before = transport.sent().size();
    hub.publish("orders", "{}");
    app.pump_ticks(2);
    check(text_of(orders_view, 5) == "not_connected" && transport.sent().size() == before,
          "a publish while down is refused and reported through the error cell");
    app.advance(1.1);
    transport.open();
    app.pump_ticks(2);
    hub.publish("orders", "{}");
    app.pump_ticks(2);
    check(text_of(orders_view, 5).empty(), "an accepted publish clears the error cell");

    // Typed publish from the component's handler path (the app-owned service).
    feed.send("seven");
    check(transport.sent().back() ==
              R"({"op":"publish","topic":"orders","data":{"id":5,"name":"seven"}})",
          "the typed topic publishes through its encoder");

    // The shipped sample page: connection status as text, and two custom properties for the sheet.
    demo::LiveFeedPage page;
    app.mount(page, *app.services());
    const tessera::ui::Node& page_view = *app.root().children()[2];
    check(inline_of(page_view, "--tone") == "var(--success)",
          "the connected tone is a custom property on the page");
    const tessera::ui::Node& meter = *page_view.children()[2];
    const tessera::ui::Node& fill = *meter.children()[0];
    check(inline_of(fill, "--fill") == "20", "the meter width is a bare-number custom property");
    transport.frame(R"({"topic":"orders","data":{"id":9,"name":"cy"}})");
    app.pump_ticks(2);
    check(inline_of(fill, "--fill") == "40" && text_of(page_view, 3) == R"({"id":9,"name":"cy"})",
          "a message restyles the meter through its custom property and shows the payload");
    transport.drop();
    app.pump_ticks(2);
    check(inline_of(page_view, "--tone") == "var(--warning)", "a drop changes the tone");
    page.unmount();

    orders.unmount();
    feed_view.unmount();
    check(hub.status().observer_count() == 0 && hub.topic("orders").observer_count() == 0,
          "unmount released every cell subscription");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen live tsx runtime tests passed\n";
    return 0;
}
