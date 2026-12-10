// SPDX-License-Identifier: MIT

// The default app mark (docs/guides/app-identity.md, ADR-128). Original artwork: four mosaic tiles
// (three squares and one turned square) on a rounded navy base, solid fills only so the static-icon
// SVG subset of the path seam renders it. The base carries its own border, so the mark reads on a
// light and on a dark background. `tessera new` writes the same bytes to assets/icon.svg.

#include "app_identity.hpp"

#include <string_view>

namespace tessera::identity {

std::string_view default_icon_svg() noexcept {
    static constexpr std::string_view kSvg =
        R"SVG(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" width="64" height="64">
  <!-- The default Tessera app mark: a mosaic tile set, one tile turned. Replace it by pointing
       app.icon at your own square SVG (docs/guides/app-identity.md). -->
  <rect x="0.75" y="0.75" width="62.5" height="62.5" rx="13.5" fill="#1E2A44" stroke="#4B5F91" stroke-width="1.5"/>
  <rect x="10" y="10" width="21" height="21" rx="4" fill="#5B8DEF"/>
  <rect x="33" y="10" width="21" height="21" rx="4" fill="#F4B942"/>
  <rect x="10" y="33" width="21" height="21" rx="4" fill="#3CC8A0"/>
  <path d="M43.5 35.5 L51.5 43.5 L43.5 51.5 L35.5 43.5 Z" fill="#EF6F6C" stroke="#EF6F6C" stroke-width="3" stroke-linejoin="round"/>
</svg>
)SVG";
    return kSvg;
}

} // namespace tessera::identity
