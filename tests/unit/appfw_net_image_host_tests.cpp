// SPDX-License-Identifier: MIT
//
// The app host's network-image stack (#1300 follow-up): `NetImageHost` builds nothing until the
// first network image (a static app starts no thread and opens no socket), then builds the stack
// once on the queue the loop drains, creates the cache directory on the executor, and serves an
// ambient binding (what generated code makes) with no `ScopedRemoteImageSource` in the app. When
// the host goes away, an ambient binding forgets its leases instead of calling a freed object.

#include "appfw_net_image_test_support.hpp"
#include "tessera/appfw/net_image_host.hpp"
#include "tessera/ui/paint/remote_image_binding.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <memory>
#include <string>

namespace net_image_test {
namespace {

using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;

// The world a window device provides: its clock, its timers, the queue its loop drains. The
// factories record what they built so a test can drive and count them.
struct World {
    World() {
        services.transport = [this](runtime::CompletionQueue& queue) {
            ++transports;
            auto made = std::make_unique<appfw::FakeNet>(queue, clock);
            net = made.get();
            for (int index = 0; index < scripted; ++index) {
                made->push_response(png_response("\"v1\""));
            }
            return std::unique_ptr<appfw::NetTransport>(std::move(made));
        };
        services.executor = [this](runtime::CompletionQueue&) {
            ++executors;
            auto made = std::make_unique<runtime::ManualIoExecutor>(32);
            executor = made.get();
            return std::unique_ptr<runtime::IoTaskExecutor>(std::move(made));
        };
        services.files = [this] {
            ++file_systems;
            auto made = std::make_unique<appfw::FakeFileSystem>();
            files = made.get();
            return std::unique_ptr<tessera::hal::FileSystem>(std::move(made));
        };
    }

    appfw::NetImageHost::QueueProvider queue_provider() {
        return [this]() -> runtime::CompletionQueue& {
            ++queue_requests;
            return completions;
        };
    }

    void pump() {
        for (int round = 0; round < 64; ++round) {
            bool progress = false;
            if (executor != nullptr) {
                progress = executor->run(16) > 0 || progress;
                progress = executor->run_completions(16) > 0 || progress;
            }
            if (net != nullptr) {
                progress = net->deliver_due() > 0 || progress;
            }
            progress = timers.fire_due(clock.now_seconds()) > 0 || progress;
            progress = completions.run(64) > 0 || progress;
            if (!progress) {
                return;
            }
        }
    }

    runtime::ManualClock clock;
    runtime::TimerQueue timers{16};
    runtime::CompletionQueue completions{256};
    appfw::NetImageHostServices services;
    appfw::FakeNet* net = nullptr;
    runtime::ManualIoExecutor* executor = nullptr;
    appfw::FakeFileSystem* files = nullptr;
    int scripted = 1;
    int transports = 0;
    int executors = 0;
    int file_systems = 0;
    int queue_requests = 0;
};

PaintData network_image(const char* url) {
    PaintData data;
    data.kind = PaintKind::Image;
    data.image_mut().asset = url;
    return data;
}

void a_static_app_builds_nothing() {
    World world;
    appfw::NetImageHostConfig config;
    config.cache_root = "/cache/app";
    appfw::NetImageHost host(config, world.queue_provider(), world.timers, world.clock,
                             world.services);
    const tessera::ui::paint::ScopedRemoteImageSource installed(&host);
    // An asset image binds nothing and asks for nothing.
    Node node(1);
    PaintData asset;
    asset.kind = PaintKind::Image;
    asset.image_mut().asset = "images/a.png";
    tessera::ui::paint::bind_remote_image(asset, &node);
    node.set_paint_data(std::move(asset));
    world.pump();
    expect(!host.started() && host.loader() == nullptr, "no stack without a network image");
    expect(world.transports == 0 && world.executors == 0 && world.file_systems == 0 &&
               world.queue_requests == 0,
           "no transport, executor, file system or queue is created");
}

void the_first_network_image_builds_the_stack_once() {
    World world;
    world.scripted = 2;
    appfw::NetImageHostConfig config;
    config.cache_root = "/cache/app";
    appfw::NetImageHost host(config, world.queue_provider(), world.timers, world.clock,
                             world.services);
    const tessera::ui::paint::ScopedRemoteImageSource installed(&host);
    Node first(1);
    PaintData data = network_image(kUrl);
    tessera::ui::paint::bind_remote_image(data, &first); // ambient: what generated code does
    first.set_paint_data(std::move(data));
    expect(host.started(), "an eager network image starts the stack");
    Node second(2);
    PaintData other = network_image("https://img.example/b.png");
    tessera::ui::paint::bind_remote_image(other, &second);
    second.set_paint_data(std::move(other));
    expect(world.transports == 1 && world.executors == 1 && world.file_systems == 1 &&
               world.queue_requests == 1,
           "the stack is built once, on the loop's queue");
    world.pump();
    auto* remote = first.paint_data()->image().remote();
    expect(remote != nullptr && remote->resolve(kUrl).state == State::ready,
           "the fetch completes through the host");
    expect(world.files != nullptr &&
               std::find(world.files->directories().begin(), world.files->directories().end(),
                         "/cache/app/images") != world.files->directories().end(),
           "the cache directory is created on the executor");
    expect(host.loader() != nullptr && host.loader()->stats().disk_writes >= 1,
           "the bytes are written to the disk cache");
}

void an_image_bound_before_the_host_adopts_it_at_paint() {
    World world;
    Node node(1);
    PaintData data = network_image(kUrl);
    tessera::ui::paint::bind_remote_image(data, &node); // built before any host exists
    node.set_paint_data(std::move(data));
    appfw::NetImageHost host(appfw::NetImageHostConfig{}, world.queue_provider(), world.timers,
                             world.clock, world.services);
    expect(!host.started(), "binding before the host starts nothing");
    const tessera::ui::paint::ScopedRemoteImageSource installed(&host);
    auto* remote = node.paint_data()->image().remote();
    expect(remote != nullptr && remote->resolve(kUrl).state == State::pending,
           "the first paint adopts the installed host");
    world.pump();
    expect(remote != nullptr && remote->resolve(kUrl).state == State::ready, "and loads");
    expect(world.file_systems == 0, "no cache root: memory only, no file system");
}

void a_destroyed_host_is_never_called() {
    World world;
    auto node = std::make_unique<Node>(1);
    {
        appfw::NetImageHost host(appfw::NetImageHostConfig{}, world.queue_provider(), world.timers,
                                 world.clock, world.services);
        (void)tessera::ui::paint::RemoteImageSource::install_current(&host);
        PaintData data = network_image(kUrl);
        tessera::ui::paint::bind_remote_image(data, node.get());
        node->set_paint_data(std::move(data));
        world.pump();
        // The host uninstalls itself as it dies (a window device torn down before its scene).
    }
    expect(tessera::ui::paint::RemoteImageSource::current() == nullptr, "the host uninstalled");
    node.reset(); // detaches the binding: its lease must be forgotten, not released
    expect(true, "no call into the destroyed host");
}

void no_transport_fails_images_without_a_stack() {
    World world;
    world.services.transport = nullptr;
    appfw::NetImageHost host(appfw::NetImageHostConfig{}, world.queue_provider(), world.timers,
                             world.clock, world.services);
    CountingWaiter waiter;
    expect(host.acquire(kUrl, &waiter) == 0 && !host.started(),
           "a build with no network back end refuses the image");
}

void the_cache_root_is_per_app() {
    expect(appfw::net_image_cache_root("/home/u/.cache", "My App!") == "/home/u/.cache/My-App-",
           "unsafe characters become '-'");
    expect(appfw::net_image_cache_root("C:\\Users\\u\\AppData\\Local\\", "notes") ==
               "C:\\Users\\u\\AppData\\Local\\notes",
           "a trailing separator is kept");
    expect(appfw::net_image_cache_root("/c", "..") == "/c/tessera-app", "no parent escapes");
    expect(appfw::net_image_cache_root("", "notes").empty(), "no base: memory only");
}

} // namespace
} // namespace net_image_test

int main() {
    using namespace net_image_test;
    a_static_app_builds_nothing();
    the_first_network_image_builds_the_stack_once();
    an_image_bound_before_the_host_adopts_it_at_paint();
    a_destroyed_host_is_never_called();
    no_transport_fails_images_without_a_stack();
    the_cache_root_is_per_app();
    return g_failures == 0 ? 0 : 1;
}
