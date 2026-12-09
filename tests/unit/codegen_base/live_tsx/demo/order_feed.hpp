// SPDX-License-Identifier: MIT
//
// The app-owned typed live service of the `codegen_live_tsx` fixture (ADR-114 section 2): what
// `ui/services.json` points at for `OrderFeed`. `latest` is a `LiveTypedTopic<Order>` observable,
// so TSX reads a record by field; `send` publishes through the topic's encoder.
#pragma once

#include "demo_types.hpp"
#include "tessera/appfw/live_typed.hpp"
#include "tessera/appfw/observable.hpp"
#include "tessera/appfw/service_id.hpp"

#include <optional>
#include <string>
#include <string_view>

namespace demo {

class OrderFeed {
public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("demo.order_feed");
    virtual ~OrderFeed() = default;
    virtual tessera::appfw::Observable<std::optional<gen::Order>>& latest() = 0;
    virtual void send(std::string_view name) = 0;
};

// Over a LiveService topic named "orders"; the decoder and encoder are the app's.
class LiveOrderFeed final : public OrderFeed {
public:
    LiveOrderFeed(tessera::appfw::LiveService& live, tessera::ui::UpdateScheduler& scheduler)
        : topic_(
              live, scheduler, "orders",
              [](std::string_view json) -> std::optional<gen::Order> {
                  const std::string text(json);
                  const auto id = text.find("\"id\":");
                  const auto name = text.find("\"name\":\"");
                  if (id == std::string::npos || name == std::string::npos) {
                      return std::nullopt;
                  }
                  gen::Order order;
                  order.id = std::stoi(text.substr(id + 5));
                  const auto begin = name + 8;
                  order.name = text.substr(begin, text.find('"', begin) - begin);
                  return order;
              },
              [](const gen::Order& order) {
                  return "{\"id\":" + std::to_string(order.id) + ",\"name\":\"" + order.name +
                         "\"}";
              }) {}

    tessera::appfw::Observable<std::optional<gen::Order>>& latest() override {
        return topic_.latest();
    }
    void send(std::string_view name) override {
        gen::Order order;
        order.id = static_cast<int>(name.size());
        order.name = std::string(name);
        (void)topic_.publish(order);
    }

private:
    tessera::appfw::LiveTypedTopic<gen::Order> topic_;
};

} // namespace demo
