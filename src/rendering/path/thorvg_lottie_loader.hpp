// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/lottie_animation.hpp"

namespace tessera::rendering::path {

// Implemented by thorvg_lottie_loader.cpp, the only file of this seam that includes ThorVG.
[[nodiscard]] std::expected<std::unique_ptr<LottieAnimation>, LottieError>
load_lottie_thorvg(std::span<const std::byte> bytes, const LottieLimits& limits);

} // namespace tessera::rendering::path
