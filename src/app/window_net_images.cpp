// SPDX-License-Identifier: MIT
//
// The window device's network-image host (#1300 follow-up, docs/design/network-images.md section
// 7): installed as the UI thread's `RemoteImageSource` so an `https://` Image works in a real app
// with no wiring, and built only when the first network image arrives.

#include "tessera/app/window_device.hpp"
#include "tessera/appfw/net_image_host.hpp"
#include "tessera/ui/paint/remote_image.hpp"

#include <memory>
#include <utility>

namespace tessera::app {

void WindowDevice::install_network_images(const WindowDeviceOptions& options) {
    if (!options.network_images || loop_ == nullptr ||
        ui::paint::RemoteImageSource::current() != nullptr) {
        // Off, no loop to drain completions, or the app (a test) installed its own source.
        return;
    }
    appfw::NetImageHostConfig config;
    config.cache_root = options.image_cache_directory.empty()
                            ? appfw::platform_cache_root(options.app_name)
                            : options.image_cache_directory;
    // Construction stores references only: no thread, socket, file or wake source until the
    // first network image calls `acquire`.
    network_images_ = std::make_unique<appfw::NetImageHost>(
        std::move(config), [this]() -> runtime::CompletionQueue& { return network_image_queue(); },
        timers_, clock_);
    (void)ui::paint::RemoteImageSource::install_current(network_images_.get());
}

// The queue the loop drains. An app that attached one (Storage, services) shares it; otherwise the
// device makes its own now, attaches it to the loop and joins its wake, so a completion wakes a
// parked window. Only the first network image gets here.
runtime::CompletionQueue& WindowDevice::network_image_queue() {
    if (runtime::CompletionQueue* attached = loop_->completion_queue(); attached != nullptr) {
        return *attached;
    }
    image_completions_ = std::make_unique<runtime::CompletionQueue>();
    loop_->set_completion_queue(image_completions_.get());
    set_completion_wake(image_completions_.get());
    return *image_completions_;
}

void WindowDevice::uninstall_network_images() noexcept {
    // The host uninstalls itself from `current()` as it dies; its stack joins the transport's and
    // the executor's threads (teardown, not a frame). Then the device's own queue is detached from
    // the loop and the wake before it is freed.
    network_images_.reset();
    if (image_completions_ != nullptr) {
        if (loop_ != nullptr && loop_->completion_queue() == image_completions_.get()) {
            loop_->set_completion_queue(nullptr);
            set_completion_wake(nullptr);
        }
        image_completions_.reset();
    }
}

} // namespace tessera::app
