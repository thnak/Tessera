// SPDX-License-Identifier: MIT
//
// Fixtures for the live service suite (ADR-112, docs/specs/live-v1.md). The deterministic stack is
// the data-layer suite's (`ManualClock`, `FakeNet`, hand-driven `TimerQueue`), plus a
// `FakeLiveTransport` and an `UpdateScheduler` that the test flushes by hand. No socket, no wall
// clock, no thread.
#pragma once

#include "appfw_data_layer_support.hpp"
#include "tessera/appfw/live_codec.hpp"
#include "tessera/appfw/live_fake.hpp"
#include "tessera/appfw/live_service.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <memory>
#include <string>
#include <utility>

namespace live_test {

namespace appfw = tessera::appfw;
namespace ui = tessera::ui;
using net_test::expect;

inline appfw::LiveConfig default_config() {
    appfw::LiveConfig config;
    config.endpoint.url = "wss://live.example/hub";
    return config;
}

struct Live {
    explicit Live(std::unique_ptr<appfw::LiveCodec> codec = appfw::make_envelope_codec(),
                  appfw::LiveConfig config = default_config())
        : service(transport, std::move(codec), stack.harness.clock, stack.harness.timers, scheduler,
                  std::move(config)) {
        service.set_query_client(&stack.client);
    }

    // Moves time forward and runs every ready stage, like one loop iteration per call.
    void advance(double seconds) {
        data_test::advance(stack, seconds);
        scheduler.flush();
    }
    void flush() {
        scheduler.flush();
    }
    [[nodiscard]] appfw::LiveStatus status() {
        return service.status().get();
    }
    // Connect and finish the handshake of the envelope dialect.
    void connect() {
        service.start();
        transport.open();
        flush();
    }

    data_test::Stack stack;
    ui::UpdateScheduler scheduler;
    appfw::FakeLiveTransport transport;
    appfw::LiveService service;
};

inline std::string rs(std::string text) {
    text.push_back('\x1e');
    return text;
}

} // namespace live_test
