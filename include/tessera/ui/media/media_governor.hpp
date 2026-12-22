// SPDX-License-Identifier: MIT
//
// `MediaResourceGovernor`: the media-side resource policy of ADR-138 section 9 and
// docs/specs/media-components-v1.md section 3.1. `preload="auto"` asks for a decoder slot; the
// governor may refuse when the player is hidden, resources are short, or the concurrent-decoder
// limit is reached, and the component records one diagnostic for each downgrade.
//
// The governor is shared by every player in the app. It is single-threaded on the UI thread; the
// player registers its persistent id and releases the slot on unmount or downgrade.

#pragma once

#include "tessera/ui/media/media_types.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::media {

class MediaResourceGovernor {
public:
    void set_resources_short(bool short_resources) noexcept {
        resources_short_ = short_resources;
    }
    [[nodiscard]] bool resources_short() const noexcept {
        return resources_short_;
    }
    // 0 = unlimited.
    void set_decoder_limit(std::size_t limit) noexcept {
        decoder_limit_ = limit;
    }
    [[nodiscard]] std::size_t decoder_limit() const noexcept {
        return decoder_limit_;
    }
    [[nodiscard]] std::size_t active_decoders() const noexcept {
        return holders_.size();
    }
    // Whether a new, visible player would get a slot now (`MediaCapabilityState::Usable`).
    [[nodiscard]] bool decoder_available() const noexcept {
        return !resources_short_ && (decoder_limit_ == 0 || holders_.size() < decoder_limit_);
    }
    [[nodiscard]] bool holds_decoder(std::string_view player) const noexcept;

    // Asks for a decoder slot. Returns the downgrade reason when refused; a granted slot is
    // recorded against `player` and released with `release_decoder`. Asking again for a player
    // that already holds a slot is granted (and returns no reason).
    [[nodiscard]] std::optional<PreloadDowngradeReason> acquire_decoder(std::string_view player,
                                                                        bool hidden);
    void release_decoder(std::string_view player);

private:
    std::vector<std::string> holders_;
    bool resources_short_ = false;
    std::size_t decoder_limit_ = 0;
};

} // namespace tessera::ui::media
