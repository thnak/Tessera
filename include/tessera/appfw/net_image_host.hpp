// SPDX-License-Identifier: MIT
//
// `NetImageHost`: the network-image source an app host installs by itself (#1300 follow-up,
// docs/design/network-images.md section 7). It is a `RemoteImageSource` that builds nothing until
// the first `https://` image asks for bytes, then builds the whole stack once: the platform
// `NetTransport` (libcurl or WinHTTP), an I/O executor, a `NetClient`, the disk cache in the app's
// cache directory and the `NetImageLoader` every call is forwarded to.
//
// Why lazy: an app with no network image must create no thread, socket or file and must idle at
// zero presents. Constructing a host only stores references and a config, so a window device can
// own one unconditionally.
//
// The completion queue is asked for at start (`QueueProvider`), not at construction, because the
// app may attach its own queue to the loop after the device is built; the host joins whichever
// queue the loop drains when the first image arrives.
//
// Threading: UI thread only, like the loader. Destruction joins the transport's and the executor's
// threads (teardown, never a frame).
#pragma once

#include "tessera/appfw/net_client.hpp"
#include "tessera/appfw/net_image_loader.hpp"
#include "tessera/appfw/net_transport.hpp"
#include "tessera/runtime/io_task_executor.hpp"
#include "tessera/ui/paint/remote_image.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace tessera::runtime {
class CompletionQueue;
class TimerQueue;
class Clock;
} // namespace tessera::runtime

namespace tessera::hal {
class FileSystem;
} // namespace tessera::hal

namespace tessera::appfw {

struct NetImageHostConfig {
    // The app's cache directory. The disk cache lives in its `images` subdirectory
    // (`net_image_cache_config`). Empty means memory only.
    std::string cache_root;
    NetImageLoaderConfig loader;
    NetClientConfig net;
};

// The factories the host builds its stack from. `platform_net_image_services()` is production;
// a test substitutes `FakeNet`, a `ManualIoExecutor` and a `FakeFileSystem`. A null transport
// factory (or one that returns null) means "no network": every network image fails.
struct NetImageHostServices {
    std::function<std::unique_ptr<NetTransport>(runtime::CompletionQueue&)> transport;
    std::function<std::unique_ptr<runtime::IoTaskExecutor>(runtime::CompletionQueue&)> executor;
    std::function<std::unique_ptr<hal::FileSystem>()> files;
};

// libcurl on Linux, WinHTTP on Windows (whichever `tessera_appfw_net` was built with), a one-worker
// `WorkerIoExecutor` (one worker keeps the cache directory's creation ahead of the first cache
// read) and the native file system.
[[nodiscard]] NetImageHostServices platform_net_image_services();

// `<base>/<app>` with `app` reduced to [A-Za-z0-9._-] (anything else becomes '-', an empty name
// becomes "tessera-app"). Empty when `base` is empty. Pure, so it is tested without an
// environment.
[[nodiscard]] std::string net_image_cache_root(std::string_view base, std::string_view app_name);

// The platform's per-user cache base: `%LOCALAPPDATA%` on Windows, `$XDG_CACHE_HOME` or
// `$HOME/.cache` elsewhere, then `net_image_cache_root`. Empty when none is set (memory only).
[[nodiscard]] std::string platform_cache_root(std::string_view app_name);

class NetImageHost final : public ui::paint::RemoteImageSource {
public:
    using QueueProvider = std::function<runtime::CompletionQueue&()>;

    // `timers` and `clock` are borrowed (the loop's) and must outlive the host.
    NetImageHost(NetImageHostConfig config, QueueProvider queue, runtime::TimerQueue& timers,
                 runtime::Clock& clock,
                 NetImageHostServices services = platform_net_image_services());
    ~NetImageHost() override;

    NetImageHost(const NetImageHost&) = delete;
    NetImageHost& operator=(const NetImageHost&) = delete;

    [[nodiscard]] std::uint64_t acquire(std::string_view url,
                                        ui::paint::RemoteImageWaiter* waiter) override;
    void release(std::uint64_t lease) noexcept override;
    [[nodiscard]] ui::paint::RemoteImageView view(std::uint64_t lease) const override;

    // Whether the stack exists (the first network image arrived).
    [[nodiscard]] bool started() const noexcept {
        return stack_ != nullptr;
    }
    // The loader once started, else null (diagnostics and tests).
    [[nodiscard]] NetImageLoader* loader() noexcept;
    [[nodiscard]] const NetImageHostConfig& config() const noexcept {
        return config_;
    }

private:
    struct Stack;
    bool ensure_started();

    NetImageHostConfig config_;
    QueueProvider queue_;
    runtime::TimerQueue* timers_ = nullptr;
    runtime::Clock* clock_ = nullptr;
    NetImageHostServices services_;
    std::unique_ptr<Stack> stack_;
    bool start_failed_ = false;
};

} // namespace tessera::appfw
