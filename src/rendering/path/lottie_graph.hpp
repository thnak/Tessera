// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/lottie_animation.hpp"

namespace tessera::rendering::path {

// ADR-127: ThorVG walks a document's references recursively and does not look for loops in them, so
// a composition that contains itself overflows the stack. This refuses, before the loader sees the
// bytes: a precomposition cycle or nesting past 16, more than 10000 layers once every
// precomposition is expanded, and a cycle through layer `parent`/matte links.
[[nodiscard]] std::expected<void, LottieError> check_lottie_graph(std::span<const std::byte> bytes);

} // namespace tessera::rendering::path
