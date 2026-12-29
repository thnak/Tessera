// SPDX-License-Identifier: MIT
//
// The async client on the background lane, and the blocking HTTP adapter over a fake transport.

#include "tessera/appfw/update/client.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "update_test_support.hpp"

using namespace update_test;

namespace {

void drain(tessera::runtime::ManualIoExecutor& executor) {
    executor.run(8);
    executor.run_completions(8);
}

void test_client_phases() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    const auto source = world.source();
    tessera::runtime::ManualIoExecutor executor;
    auto engine =
        std::make_shared<UpdateEngine>(world.engine_config(), world.fs, world.host, *source);
    UpdateClient client(engine, executor);
    bool offered = false;
    bool staged = false;
    CHECK(!client.download({}));
    CHECK(client.check([&](auto result) { offered = result && result->offer; }));
    CHECK(client.phase() == ClientPhase::Checking);
    CHECK(!client.check({})); // one at a time
    CHECK(executor.lane_stats(tessera::runtime::IoLane::Background).posted == 1);
    CHECK(!offered); // nothing ran on the calling thread
    drain(executor);
    CHECK(offered && client.phase() == ClientPhase::Available);
    CHECK(client.download([&](auto result) { staged = result.has_value(); }));
    drain(executor);
    CHECK(staged && client.phase() == ClientPhase::Staged);
    CHECK(client.progress().done == client.progress().total && client.progress().total > 0);
}

void test_destroyed_client_calls_nothing() {
    World world;
    CHECK(world.publish("1.1.0").has_value());
    const auto source = world.source();
    tessera::runtime::ManualIoExecutor executor;
    bool called = false;
    {
        UpdateClient client(
            std::make_shared<UpdateEngine>(world.engine_config(), world.fs, world.host, *source),
            executor);
        CHECK(client.check([&](auto) { called = true; }));
    }
    drain(executor);
    CHECK(!called);
}

class EchoTransport final : public tessera::appfw::NetTransport {
public:
    explicit EchoTransport(tessera::runtime::CompletionQueue& completions)
        : completions_(completions) {}
    bool start(const tessera::appfw::NetRequest& request, tessera::runtime::CancellationToken,
               Completion on_done) override {
        tessera::appfw::NetResponse response;
        response.status = 200;
        response.body = "answer to " + request.url;
        return completions_.post(tessera::runtime::CompletionPriority::Background,
                                 [done = std::move(on_done), response] { done(response); });
    }
    bool available() const noexcept override {
        return true;
    }
    std::string_view name() const noexcept override {
        return "echo";
    }

private:
    tessera::runtime::CompletionQueue& completions_;
};

void test_blocking_http() {
    tessera::runtime::ManualClock clock;
    const BlockingHttp http = blocking_http(
        [](tessera::runtime::CompletionQueue& completions) {
            return std::make_unique<EchoTransport>(completions);
        },
        clock);
    tessera::appfw::NetRequest request;
    request.url = "https://updates.test/a";
    const auto result = http(request, {});
    CHECK(result && result->body == "answer to https://updates.test/a");
    request.url = "http://updates.test/a";
    CHECK(!http(request, {})); // cleartext never reaches the transport
}

} // namespace

int main() {
    test_client_phases();
    test_destroyed_client_calls_nothing();
    test_blocking_http();
    return g_failures == 0 ? 0 : 1;
}
