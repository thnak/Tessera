// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/glyph_atlas.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace tessera::ui::text {

// A glyph page rasterized at build time (ADR-145 decision 1, issue #1860): the first-screen
// characters of the critical fonts ship in the binary, so the first frame copies their bitmaps into
// the atlas instead of running FreeType. Glyphs outside the page rasterize on demand as before.
//
// The page is only a latency hint. A blob built by another FreeType version, for other font files,
// or for a hinting, AA mode or render scale the atlas does not use contributes nothing, and a
// malformed blob stops at the first bad record.

struct GlyphPageRequest {
    // UTF-8 text the first screen draws. Every code point's glyph is baked for every face, plus the
    // glyphs shaping this text produces (ligatures and other substitutions).
    std::string_view text;
    std::span<const std::uint16_t> css_sizes;
    // Render-scale ladder steps to bake; other values are quantized.
    std::span<const float> render_scales;
    // Also bake the LCD coverage windows with a horizontal stripe use (the default AA policy).
    bool lcd = true;
};

// The most glyph bitmaps one page may carry.
inline constexpr std::size_t kMaxGlyphPageRecords = 65536;

// The build-time half. `rasterizers` is the app's font stack in the order it loads it. Returns an
// empty vector for an empty request or one over `kMaxGlyphPageRecords`. Allocates; never a
// runtime-path call.
[[nodiscard]] std::vector<std::uint8_t>
build_glyph_page(std::span<GlyphRasterizer* const> rasterizers, const GlyphPageRequest& request);

// Places the page's glyphs that match `atlas` (faces, hinting, AA mode) and `render_scale`.
// Returns how many glyphs are cached from the page.
std::size_t seed_glyph_atlas(GlyphAtlas& atlas, std::span<const std::uint8_t> page,
                             float render_scale);

} // namespace tessera::ui::text
