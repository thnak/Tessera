// SPDX-License-Identifier: MIT
//
// The media provider of the platform this build runs on (issue #1303): Media Foundation on Windows.
// The other platforms have none yet. `app::PlatformMedia` puts it into a window.

#pragma once

#include "tessera/ui/media/media_byte_source.hpp"
#include "tessera/ui/media/media_provider.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <string_view>

namespace tessera::ui::media {

struct PlatformMediaConfig {
    // `ExternalTextureCaps::adapter_luid` of the device that draws the pictures, 0 while there is
    // none. Asked on the UI thread, again and again, because a recovery can change the adapter.
    // Empty or 0 decodes on the default adapter.
    std::function<std::uint64_t()> adapter_luid = nullptr;
    // Opens `https` sources. Empty refuses them with `network`.
    MediaByteSourceFactory open_url = nullptr;
};

// The provider's id in the registry, for diagnostics; empty where there is no provider.
[[nodiscard]] std::string_view platform_media_provider_id() noexcept;

// Null where there is no provider. Its destructor waits for the decode threads.
[[nodiscard]] std::unique_ptr<MediaProvider>
create_platform_media_provider(PlatformMediaConfig config = {});

} // namespace tessera::ui::media
