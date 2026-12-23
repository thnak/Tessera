// SPDX-License-Identifier: MIT
//
// The media provider of the platform this build runs on (issue #1303): Media Foundation on Windows,
// GStreamer on Linux (loaded at run time; absent without its headers at build time). The other
// platforms have none yet. `app::PlatformMedia` puts it into a window.

#pragma once

#include "tessera/rendering/rhi/external_texture.hpp"
#include "tessera/ui/media/media_byte_source.hpp"
#include "tessera/ui/media/media_provider.hpp"

#include <functional>
#include <memory>
#include <string_view>

namespace tessera::ui::media {

struct PlatformMediaConfig {
    // `Device::external_texture_caps()` of the device that draws the pictures, or the default value
    // while there is none: the pictures are decoded on its adapter and shared in a form it imports.
    // Asked on the UI thread, again and again, because a recovery can change the device. Empty
    // decodes NV12 on the default adapter.
    std::function<rendering::rhi::ExternalTextureCaps()> texture_caps = nullptr;
    // Opens `https` sources. Empty refuses them with `network`.
    MediaByteSourceFactory open_url = nullptr;
};

// The provider's id in the registry, for diagnostics; empty where there is no provider.
[[nodiscard]] std::string_view platform_media_provider_id() noexcept;

// Null where there is no provider. Its destructor waits for the decode threads.
[[nodiscard]] std::unique_ptr<MediaProvider>
create_platform_media_provider(PlatformMediaConfig config = {});

} // namespace tessera::ui::media
