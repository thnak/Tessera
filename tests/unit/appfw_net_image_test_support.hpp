// SPDX-License-Identifier: MIT
//
// The deterministic stack under `NetImageLoader` (#1300): `ManualClock`, `FakeNet` behind a real
// `NetClient`, a hand-driven `TimerQueue` and completion queue, and an optional disk cache over a
// `FakeFileSystem` and its own `ManualIoExecutor`. Nothing opens a socket, touches a disk, sleeps
// or reads a wall clock.

#pragma once

#include "remote_image_test_support.hpp"
#include "tessera/appfw/filesystem_fake.hpp"
#include "tessera/appfw/net_client.hpp"
#include "tessera/appfw/net_fake.hpp"
#include "tessera/appfw/net_image_loader.hpp"
#include "tessera/appfw/storage_cache.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace net_image_test {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;
using Failure = tessera::ui::paint::RemoteImageFailure;
using State = tessera::ui::paint::RemoteImageState;

inline int g_failures = 0;

inline void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "appfw_net_image: " << message << "\n";
        ++g_failures;
    }
}

constexpr const char* kUrl = "https://img.example/photos/a.png?token=secret";

struct CountingWaiter final : tessera::ui::paint::RemoteImageWaiter {
    void on_remote_image_changed() override {
        ++changes;
    }
    int changes = 0;
};

inline appfw::NetResponse png_response(std::string etag = {}, std::string modified = {}) {
    appfw::NetResponse response;
    response.status = 200;
    response.body = remote_image_test::tiny_png_string();
    if (!etag.empty()) {
        response.headers.emplace_back("ETag", std::move(etag));
    }
    if (!modified.empty()) {
        response.headers.emplace_back("Last-Modified", std::move(modified));
    }
    return response;
}

inline appfw::NetResponse status_response(int status) {
    appfw::NetResponse response;
    response.status = status;
    return response;
}

// The disk half, separate so a test can build a second loader over the same files (a restart).
struct Disk {
    Disk() = default;
    explicit Disk(appfw::CacheConfig config)
        : cache_config(std::move(config)) {}
    appfw::CacheConfig cache_config = appfw::net_image_cache_config("/cache");
    runtime::ManualIoExecutor executor{32};
    appfw::FakeFileSystem files;
    std::unique_ptr<appfw::CacheStore> store =
        std::make_unique<appfw::CacheStore>(cache_config, executor, files);
};

struct Harness {
    explicit Harness(appfw::NetImageLoaderConfig cfg = {}, Disk* disk = nullptr)
        : loader(std::move(cfg), client, disk != nullptr ? disk->store.get() : nullptr),
          disk_(disk) {}

    // Every stage until nothing moves: net executor, back-end delivery, timers, completions, and
    // the disk executor with its completions (which the cache delivers on the draining thread).
    std::size_t pump(std::size_t budget = 64) {
        std::size_t rounds = 0;
        for (; rounds < budget; ++rounds) {
            bool progress = executor.run_one();
            progress = executor.run_completion_one() || progress;
            progress = fake.deliver_due() > 0 || progress;
            progress = timers.fire_due(clock.now_seconds()) > 0 || progress;
            progress = completions.run(64) > 0 || progress;
            if (disk_ != nullptr) {
                progress = disk_->executor.run(16) > 0 || progress;
                progress = disk_->executor.run_completions(16) > 0 || progress;
            }
            if (!progress) {
                break;
            }
        }
        return rounds;
    }
    void advance(double seconds) {
        clock.advance(seconds);
        (void)pump();
    }

    runtime::ManualClock clock;
    runtime::CompletionQueue completions{256};
    runtime::TimerQueue timers{16};
    runtime::ManualIoExecutor executor{32};
    appfw::FakeNet fake{completions, clock};
    appfw::NetClient client{appfw::NetClientConfig{}, fake, executor, completions, timers, clock};
    appfw::NetImageLoader loader;

private:
    Disk* disk_ = nullptr;
};

inline std::string body_of(const tessera::ui::paint::RemoteImageView& view) {
    return std::string(reinterpret_cast<const char*>(view.bytes.data()), view.bytes.size());
}

} // namespace net_image_test
