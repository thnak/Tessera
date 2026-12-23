// SPDX-License-Identifier: MIT
//
// Playback in a window with the platform's own codecs and audio device
// (docs/design/media-engine/windows.md): the whole registration an application needs.
//
//   tessera::app::WindowHost window(root, sheet, options, &scheduler);
//   tessera::app::PlatformMedia media(window);
//   auto behaviors = tessera::app::bind_behaviors(window, app, media.host());
//
// Declare it after the window and before the behavior binding, one per window. Link
// `tessera_media_platform`. On Linux the sources play without sound for now. On a platform without
// a provider every source ends in `unsupported_format`, with the poster and the error of the
// chrome.

#pragma once

#include "tessera/app/window.hpp"
#include "tessera/app/window_media.hpp"
#include "tessera/hal/platform_audio_output.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/media/media_service.hpp"
#include "tessera/ui/media/platform_media.hpp"

#include <memory>
#include <string>
#include <utility>

namespace tessera::app {

struct PlatformMediaOptions {
    // Opens `https` sources (`appfw::http_media_sources`). Empty plays local files only.
    ui::media::MediaByteSourceFactory open_url = nullptr;
    diagnostics::Logger* logger = nullptr;
    ui::media::MediaChromeStrings strings = {};
};

class PlatformMedia final {
public:
    explicit PlatformMedia(WindowHost& window, PlatformMediaOptions options = {})
        : audio_(hal::create_audio_output()),
          service_({.audio = audio_.get(), .logger = options.logger}),
          window_media_(window, with_provider(service_, window, std::move(options.open_url)),
                        std::move(options.strings)) {}
    PlatformMedia(const PlatformMedia&) = delete;
    PlatformMedia& operator=(const PlatformMedia&) = delete;

    [[nodiscard]] ui::media::MediaHost* host() noexcept {
        return window_media_.host();
    }
    // For another provider, the decoder limit or `can_decode`.
    [[nodiscard]] ui::media::MediaService& service() noexcept {
        return service_;
    }

private:
    // The pictures are decoded on the adapter the window draws with: a shared texture opens nowhere
    // else, and on a machine with two GPUs the default one can be the other. They come in a form
    // its driver imports.
    static ui::media::MediaService& with_provider(ui::media::MediaService& service,
                                                  WindowHost& window,
                                                  ui::media::MediaByteSourceFactory open_url) {
        ui::media::PlatformMediaConfig config;
        config.texture_caps = [&window]() -> rendering::rhi::ExternalTextureCaps {
            const rendering::rhi::Device* const device = window.device();
            return device != nullptr ? device->external_texture_caps()
                                     : rendering::rhi::ExternalTextureCaps{};
        };
        config.open_url = std::move(open_url);
        if (std::unique_ptr<ui::media::MediaProvider> provider =
                ui::media::create_platform_media_provider(std::move(config))) {
            (void)service.add_provider(std::string(ui::media::platform_media_provider_id()),
                                       std::move(provider));
        }
        return service;
    }

    // The players go first, then the decode threads, then the device threads.
    std::unique_ptr<hal::AudioOutput> audio_;
    ui::media::MediaService service_;
    WindowMedia window_media_;
};

} // namespace tessera::app
