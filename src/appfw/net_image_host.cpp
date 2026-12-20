// SPDX-License-Identifier: MIT
//
// The lazily built network-image stack an app host owns (#1300 follow-up). See net_image_host.hpp.

#include "tessera/appfw/net_image_host.hpp"
#include "tessera/appfw/storage_cache.hpp"
#include "tessera/hal/filesystem.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/worker_io_executor.hpp"

#if defined(TESSERA_NET_HAS_CURL)
#include "tessera/appfw/net_curl.hpp"
#elif defined(TESSERA_NET_HAS_WINHTTP)
#include "tessera/appfw/net_winhttp.hpp"
#endif

#include <cstdlib>
#include <string>
#include <utility>

namespace tessera::appfw {
namespace {

std::string read_env(const char* name) {
#if defined(_MSC_VER)
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, name) != 0 || value == nullptr) {
        return {};
    }
    std::string out(value);
    std::free(value);
    return out;
#else
    // Read once at host start-up on the UI thread, never on a frame path.
    const char* value = std::getenv(name); // NOLINT(concurrency-mt-unsafe)
    return value != nullptr ? std::string(value) : std::string();
#endif
}

// Every prefix of `path` ending at a separator, then `path` itself, created in order. Errors are
// ignored: an existing directory is the common case, and a directory that cannot be made only
// costs the disk cache (its writes fail and are counted), never an image.
void create_directories(hal::FileSystem& files, const std::string& path) {
    for (std::size_t index = 1; index < path.size(); ++index) {
        if (path[index] == '/' || path[index] == '\\') {
            if (auto made = files.create_directory(path.substr(0, index)); !made) {
                continue; // an existing directory is the common case
            }
        }
    }
    if (auto made = files.create_directory(path); !made) {
        return; // the disk cache's writes fail and are counted; the image never depends on it
    }
}

} // namespace

struct NetImageHost::Stack {
    // Declaration order is destruction order reversed: the loader goes first, then the cache and
    // the client that it borrows, then the executor and transport they borrow, then the files.
    std::unique_ptr<hal::FileSystem> files;
    std::unique_ptr<NetTransport> transport;
    std::unique_ptr<runtime::IoTaskExecutor> executor;
    std::unique_ptr<NetClient> client;
    std::unique_ptr<CacheStore> disk;
    std::unique_ptr<NetImageLoader> loader;
};

NetImageHostServices platform_net_image_services() {
    NetImageHostServices services;
#if defined(TESSERA_NET_HAS_CURL)
    services.transport = [](runtime::CompletionQueue& queue) -> std::unique_ptr<NetTransport> {
        return std::make_unique<CurlTransport>(queue);
    };
#elif defined(TESSERA_NET_HAS_WINHTTP)
    services.transport = [](runtime::CompletionQueue& queue) -> std::unique_ptr<NetTransport> {
        return std::make_unique<WinHttpTransport>(queue);
    };
#endif
    services.executor =
        [](runtime::CompletionQueue& queue) -> std::unique_ptr<runtime::IoTaskExecutor> {
        runtime::WorkerIoExecutor::Config config;
        config.workers = 1;
        // Cache writes and disk reads are deferred work: OS-background priority (#1859).
        config.use_native_background_priority = true;
        return std::make_unique<runtime::WorkerIoExecutor>(queue, config);
    };
    services.files = [] { return hal::create_native_file_system(); };
    return services;
}

std::string net_image_cache_root(std::string_view base, std::string_view app_name) {
    if (base.empty()) {
        return {};
    }
    std::string name;
    for (const char c : app_name) {
        const bool keep = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        name.push_back(keep ? c : '-');
    }
    if (name.empty() || name.find_first_not_of(".-") == std::string::npos) {
        name = "tessera-app";
    }
    std::string root(base);
    if (root.back() != '/' && root.back() != '\\') {
        root.push_back('/');
    }
    root += name;
    return root;
}

std::string platform_cache_root(std::string_view app_name) {
#if defined(_WIN32)
    return net_image_cache_root(read_env("LOCALAPPDATA"), app_name);
#else
    std::string base = read_env("XDG_CACHE_HOME");
    if (base.empty()) {
        const std::string home = read_env("HOME");
        if (!home.empty()) {
            base = home + "/.cache";
        }
    }
    return net_image_cache_root(base, app_name);
#endif
}

NetImageHost::NetImageHost(NetImageHostConfig config, QueueProvider queue,
                           runtime::TimerQueue& timers, runtime::Clock& clock,
                           NetImageHostServices services)
    : config_(std::move(config)),
      queue_(std::move(queue)),
      timers_(&timers),
      clock_(&clock),
      services_(std::move(services)) {}

NetImageHost::~NetImageHost() {
    // Uninstall first, so an ambient binding destroyed later sees another source and forgets its
    // leases instead of releasing them into this object.
    if (RemoteImageSource::current() == this) {
        (void)RemoteImageSource::install_current(nullptr);
    }
}

bool NetImageHost::ensure_started() {
    if (stack_ != nullptr) {
        return true;
    }
    if (start_failed_ || !queue_ || !services_.transport || !services_.executor) {
        start_failed_ = true;
        return false;
    }
    start_failed_ = true; // cleared once the whole stack stands
    runtime::CompletionQueue& queue = queue_();
    auto stack = std::make_unique<Stack>();
    stack->transport = services_.transport(queue);
    stack->executor = services_.executor(queue);
    if (stack->transport == nullptr || stack->executor == nullptr) {
        return false;
    }
    stack->client = std::make_unique<NetClient>(config_.net, *stack->transport, *stack->executor,
                                                queue, *timers_, *clock_);
    if (!config_.cache_root.empty() && services_.files) {
        stack->files = services_.files();
    }
    if (stack->files != nullptr) {
        CacheConfig cache = net_image_cache_config(config_.cache_root);
        // The directory is made on the executor, never on the UI thread. It is the first task the
        // executor sees, and the platform executor has one worker, so it runs before any cache
        // read.
        hal::FileSystem* files = stack->files.get();
        (void)stack->executor->post(runtime::IoTask{
            [files, root = cache.root] { create_directories(*files, root); }, [] {}});
        stack->disk = std::make_unique<CacheStore>(std::move(cache), *stack->executor, *files);
    }
    stack->loader =
        std::make_unique<NetImageLoader>(config_.loader, *stack->client, stack->disk.get());
    stack_ = std::move(stack);
    start_failed_ = false;
    return true;
}

std::uint64_t NetImageHost::acquire(std::string_view url, ui::paint::RemoteImageWaiter* waiter) {
    if (!ensure_started()) {
        return 0;
    }
    return stack_->loader->acquire(url, waiter);
}

void NetImageHost::release(std::uint64_t lease) noexcept {
    if (stack_ != nullptr) {
        stack_->loader->release(lease);
    }
}

ui::paint::RemoteImageView NetImageHost::view(std::uint64_t lease) const {
    if (stack_ == nullptr) {
        return {};
    }
    return stack_->loader->view(lease);
}

NetImageLoader* NetImageHost::loader() noexcept {
    return stack_ != nullptr ? stack_->loader.get() : nullptr;
}

} // namespace tessera::appfw
