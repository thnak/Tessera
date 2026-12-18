// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_governor.hpp"

#include <algorithm>

namespace tessera::ui::media {

bool MediaResourceGovernor::holds_decoder(std::string_view player) const noexcept {
    return std::ranges::find(holders_, player) != holders_.end();
}

std::optional<PreloadDowngradeReason>
MediaResourceGovernor::acquire_decoder(std::string_view player, bool hidden) {
    if (hidden) {
        return PreloadDowngradeReason::Hidden;
    }
    if (resources_short_) {
        return PreloadDowngradeReason::ResourcesShort;
    }
    if (holds_decoder(player)) {
        return std::nullopt;
    }
    if (decoder_limit_ != 0 && holders_.size() >= decoder_limit_) {
        return PreloadDowngradeReason::DecoderLimit;
    }
    holders_.emplace_back(player);
    return std::nullopt;
}

void MediaResourceGovernor::release_decoder(std::string_view player) {
    std::erase(holders_, std::string(player));
}

} // namespace tessera::ui::media
