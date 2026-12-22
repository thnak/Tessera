// SPDX-License-Identifier: MIT
//
// Playback in a window (docs/design/media-engine/runtime.md): connects the app's `MediaService` to
// one `WindowHost`, so the `Video` and `AudioPlayer` nodes of its scene have a device to show
// pictures on, a wake for a parked window and the fullscreen operation.
//
//   tessera::ui::media::MediaService service({.audio = &audio_output});
//   (void)service.add_provider("media-foundation", ...);
//   tessera::app::WindowHost window(root, sheet, options, &scheduler);
//   tessera::app::WindowMedia media(window, service);
//   auto behaviors = tessera::app::bind_behaviors(window, app, media.host());
//
// Declare it after the window and the service and before the behavior binding. One service per
// window: a service wakes one host.

#pragma once

#include "tessera/app/window.hpp"
#include "tessera/runtime/steady_clock.hpp"
#include "tessera/ui/media/media_host.hpp"

#include <utility>

namespace tessera::app {

class WindowMedia final {
public:
    WindowMedia(WindowHost& window, ui::media::MediaService& service,
                ui::media::MediaChromeStrings strings = {})
        : window_(&window),
          host_(service, clock_, config_for(window, std::move(strings))) {
        (void)window.host().add_node_paint_hook(host_);
    }
    ~WindowMedia() {
        (void)window_->host().remove_node_paint_hook(host_);
    }
    WindowMedia(const WindowMedia&) = delete;
    WindowMedia& operator=(const WindowMedia&) = delete;

    [[nodiscard]] ui::media::MediaHost* host() noexcept {
        return &host_;
    }

private:
    [[nodiscard]] static ui::media::MediaHostConfig
    config_for(WindowHost& window, ui::media::MediaChromeStrings strings) {
        ui::media::MediaHostConfig config;
        config.device = [&window] { return window.video_device(); };
        config.wake = [&window] { window.wake(); };
        config.root = [&window] { return &window.host().root_node(); };
        if (window.fullscreen_supported()) {
            config.set_fullscreen = [&window](bool on) { window.set_fullscreen(on); };
            config.fullscreen = [&window] { return window.fullscreen(); };
        }
        config.strings = std::move(strings);
        return config;
    }

    WindowHost* window_;
    runtime::SteadyClock clock_;
    ui::media::MediaHost host_;
};

} // namespace tessera::app
