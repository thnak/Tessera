// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/text/glyph_raster.hpp"

#include <cstdint>
#include <functional>
#include <span>
#include <unordered_map>
#include <vector>

namespace tessera::ui::text {

struct GlyphAtlasConfig {
    std::uint32_t page_width = 512;
    std::uint32_t page_height = 512;
    std::uint32_t max_pages = 4;
    std::uint32_t padding = 1;
    // How every glyph in this atlas is hinted. One atlas is one render scale, so the hinting that
    // scale selects is a property of the whole atlas, not of a glyph key.
    GlyphHinting hinting = GlyphHinting::Font;
    // How every glyph in this atlas is rasterized (display-aware-rendering.md section 3.4). Like
    // `hinting`, this is atlas identity rather than a glyph key: one atlas is one (mode, hinting)
    // pair, so a page never mixes coverage layouts and the shader that samples it is fixed.
    //
    // Cost: LCD stores three coverage bytes per pixel, so a page holds about a third as many glyphs
    // as the same page in grayscale. The page count, the shelf packing and the LRU eviction rule
    // are unchanged - the budget is still `max_pages` pages, they simply fill up sooner.
    GlyphAaMode aa_mode = GlyphAaMode::Grayscale;
};

// Placement of one glyph in a page. `has_bitmap` is false for whitespace and for glyphs the
// atlas could not place this frame; such entries still carry the advance. `advance` is in the
// bitmap's device pixels - the `pixel_size` key, not the CSS size a caller passed to
// `TextRenderer::draw`.
// A rectangle of page texels (`GlyphAtlas::take_dirty`). Zero width or height means "nothing".
struct GlyphAtlasRect {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    [[nodiscard]] bool empty() const noexcept {
        return width == 0 || height == 0;
    }
};

struct GlyphAtlasEntry {
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    // The bitmap's physical extent in page pixels. For an LCD entry `width` is three times the
    // glyph's pixel footprint, because the page stores one sample per subpixel; `channels` says
    // which it is, so a renderer never has to guess from the atlas config (a glyph that fell back
    // to grayscale inside an LCD atlas keeps `channels == 1`).
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::int32_t bearing_x = 0;
    std::int32_t bearing_y = 0;
    float advance = 0.0f;
    std::uint16_t page = 0;
    bool has_bitmap = false;
    // Coverage samples per pixel in the page: 1 for grayscale, 3 for LCD (R, G, B interleaved). The
    // glyph's pixel footprint is `width / channels`.
    std::uint8_t channels = 1;
    // The page pixels hold the glyph's own colors (straight alpha) instead of white coverage, so a
    // renderer draws it untinted, keeping only the text color's opacity.
    bool color = false;
};

// One cached glyph's identity, as `GlyphAtlas::working_set` reports it.
struct GlyphAtlasKey {
    std::uint32_t glyph_index = 0;
    std::uint16_t pixel_size = 0;
    std::uint16_t face = 0;
    std::uint8_t x_subpixel = 0;
};

struct GlyphAtlasStats {
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t evictions = 0;
    std::uint64_t dropped = 0;
};

// Bounded, deterministic glyph atlas. Pages are packed in insertion order with shelves; when all
// pages are full the least-recently-used page is cleared, but never a page touched in the current
// frame. Pages store RGBA8 (white RGB, coverage alpha) so the batched 2D shader needs no special
// swizzle. An LCD atlas keeps the same page format but stores coverage in RGB instead: one texel
// per subpixel sample, with the per-pixel maximum in alpha so the page still means something to the
// grayscale pipeline. The texture upload is therefore unchanged; only the entry's `channels` and
// the quad width differ.
class GlyphAtlas {
public:
    explicit GlyphAtlas(GlyphRasterizer& rasterizer, GlyphAtlasConfig config = {});

    // A font stack: `rasterizers[i]` draws the glyphs whose `Glyph::face` is i (FallbackShaper).
    // Entries are keyed by (face, glyph, size), so equal glyph ids of different faces never
    // collide. The rasterizers must outlive the atlas. A face index outside the stack yields an
    // empty entry with no bitmap and no advance.
    explicit GlyphAtlas(std::vector<GlyphRasterizer*> rasterizers, GlyphAtlasConfig config = {});

    // References stay valid until the next get() that inserts or evicts.
    const GlyphAtlasEntry& get(char32_t codepoint, std::uint16_t pixel_size,
                               std::uint16_t face = 0);
    // `x_subpixel` (0..3, quarter pixels) is part of the key: the same glyph at two origin
    // fractions is two bitmaps. 0 is the whole-pixel bitmap every existing caller uses.
    const GlyphAtlasEntry& get_glyph(std::uint32_t glyph_index, std::uint16_t pixel_size,
                                     std::uint16_t face = 0, std::uint8_t x_subpixel = 0);
    [[nodiscard]] const GlyphAtlasEntry* find(char32_t codepoint, std::uint16_t pixel_size,
                                              std::uint16_t face = 0) const;
    [[nodiscard]] const GlyphAtlasEntry* find_glyph(std::uint32_t glyph_index,
                                                    std::uint16_t pixel_size,
                                                    std::uint16_t face = 0,
                                                    std::uint8_t x_subpixel = 0) const;
    // Every glyph the atlas holds (with or without a bitmap), sorted by (face, size, glyph,
    // subpixel) so the result does not depend on hash order. Allocates; a scale-step call, never a
    // frame-path call.
    [[nodiscard]] std::vector<GlyphAtlasKey> working_set() const;
    // Adds a glyph whose bitmap was rasterized elsewhere (a worker, #948) exactly as a cache miss
    // would have placed it, so the page bytes equal what `get_glyph` produces for the same key and
    // bitmap. A key already present is left alone. Returns whether the glyph is now cached (false
    // when the atlas had no room; the glyph is then rasterized on demand like any other miss).
    bool insert_prerasterized(const GlyphAtlasKey& key, const GlyphBitmap& bitmap);
    [[nodiscard]] std::size_t face_count() const {
        return rasterizers_.size();
    }
    // `FontFace::identity` of face `face`; 0 outside the stack.
    [[nodiscard]] std::uint64_t face_identity(std::uint16_t face) const noexcept {
        return face < rasterizers_.size() ? rasterizers_[face]->face().identity() : 0;
    }
    [[nodiscard]] GlyphHinting hinting() const noexcept {
        return config_.hinting;
    }

    void begin_frame();
    void touch(const GlyphAtlasEntry& entry);

    [[nodiscard]] std::span<const std::uint8_t> page_pixels(std::uint16_t page) const;
    [[nodiscard]] std::uint32_t page_generation(std::uint16_t page) const;

    // The union of the texels written to `page` since the last `take_dirty` of that page, in page
    // texels (an LCD entry counts its physical, three-samples-per-pixel width). Empty when nothing
    // was written. Taking clears it, so the consumer owns "what the GPU copy lacks": the renderer
    // takes it when it creates or refreshes the page texture and uploads just that rectangle
    // (RHI 1.9 `Texture::write_region`) instead of the whole page (issue #681).
    //
    // A new or reset page does not report its whole extent (issue #949): the texture holds no
    // glyph below the used shelf extent, so the first take reports full-width rows from the top
    // down to the used extent plus one padding row (a linear filter reads one texel past a glyph).
    // Whenever a later glyph reaches rows the GPU copy has never been given, the rect widens to
    // those rows at full width, so every row above the used extent is always in sync and a sampled
    // texel is never one the texture was merely created with.
    [[nodiscard]] GlyphAtlasRect take_dirty(std::uint16_t page);
    // What a texture created without pixels needs: the used extent of `page` from the top, however
    // much of it an earlier `take_dirty` already reported. Clears the dirty rectangle.
    [[nodiscard]] GlyphAtlasRect take_used_extent(std::uint16_t page);
    [[nodiscard]] std::uint32_t page_count() const {
        return static_cast<std::uint32_t>(pages_.size());
    }
    [[nodiscard]] std::uint32_t page_width() const {
        return config_.page_width;
    }
    [[nodiscard]] std::uint32_t page_height() const {
        return config_.page_height;
    }
    [[nodiscard]] const GlyphAtlasStats& stats() const {
        return stats_;
    }
    [[nodiscard]] GlyphAaMode aa_mode() const noexcept {
        return config_.aa_mode;
    }

private:
    struct Key {
        std::uint32_t glyph_index = 0;
        std::uint16_t pixel_size = 0;
        std::uint16_t face = 0;
        std::uint8_t x_subpixel = 0;

        bool operator==(const Key& other) const {
            return glyph_index == other.glyph_index && pixel_size == other.pixel_size &&
                   face == other.face && x_subpixel == other.x_subpixel;
        }
    };

    struct KeyHash {
        std::size_t operator()(const Key& key) const noexcept {
            const std::uint64_t value = (static_cast<std::uint64_t>(key.glyph_index) << 32) |
                                        (static_cast<std::uint64_t>(key.face) << 16) |
                                        key.pixel_size;
            return std::hash<std::uint64_t>{}(value ^
                                              (static_cast<std::uint64_t>(key.x_subpixel) << 61));
        }
    };

    struct Page {
        std::vector<std::uint8_t> pixels;
        GlyphAtlasRect dirty;
        std::uint32_t shelf_y = 0;
        std::uint32_t shelf_height = 0;
        std::uint32_t shelf_x = 0;
        // Rows [0, synced_rows) of the GPU copy match `pixels`; the rows below are whatever the
        // texture was created with. `take_dirty` grows it as the used extent grows.
        std::uint32_t synced_rows = 0;
        std::uint64_t last_used_frame = 0;
        std::uint32_t generation = 0;
    };

    // Places `bitmap` for `key` and records the entry; the shared tail of a miss and a prewarm.
    // Returns the cached entry, or the uncached one when no page had room.
    const GlyphAtlasEntry& place(const Key& key, const GlyphBitmap& bitmap);
    bool pack(Page& page, std::uint32_t width, std::uint32_t height, std::uint32_t& x,
              std::uint32_t& y);
    void reset_page(Page& page);
    [[nodiscard]] std::int32_t evict_page();
    void upload(Page& page, const GlyphBitmap& bitmap, std::uint32_t x, std::uint32_t y);
    static void mark_dirty(Page& page, std::uint32_t x, std::uint32_t y, std::uint32_t width,
                           std::uint32_t height);

    std::vector<GlyphRasterizer*> rasterizers_;
    GlyphAtlasConfig config_;
    std::vector<Page> pages_;
    std::unordered_map<Key, GlyphAtlasEntry, KeyHash> entries_;
    GlyphAtlasEntry uncached_;
    GlyphAtlasStats stats_;
    std::uint64_t frame_ = 0;
};

} // namespace tessera::ui::text
