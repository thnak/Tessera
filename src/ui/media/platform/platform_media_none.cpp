// SPDX-License-Identifier: MIT

#include "tessera/ui/media/platform_media.hpp"

namespace tessera::ui::media {

std::string_view platform_media_provider_id() noexcept {
    return {};
}

std::unique_ptr<MediaProvider> create_platform_media_provider(PlatformMediaConfig /*config*/) {
    return nullptr;
}

} // namespace tessera::ui::media
