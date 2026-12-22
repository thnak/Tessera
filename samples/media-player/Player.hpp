// SPDX-License-Identifier: MIT
// Developer-owned half of the media-player sample (ADR-040): it sets the props `Player.tsx` takes.
#pragma once

#include "Player.g.hpp"

#include <string>
#include <utility>

namespace media_sample {

class Player final : public gen::PlayerBase<Player> {
public:
    Player(std::string src, double volume) {
        prop_src_ = std::move(src);
        prop_volume_ = volume;
    }

private:
    friend struct gen::PlayerBase<Player>;
};

} // namespace media_sample
