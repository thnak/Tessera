// SPDX-License-Identifier: MIT

#include "font_face_state.hpp"
#include "tessera/ui/text/glyph_raster.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <utility>

namespace tessera::ui::text {

namespace {

// A hollow box on the baseline, used when a face's own .notdef has no ink (some fonts ship an empty
// one), so a character no face of the stack covers is still visible. Fixed proportions of the pixel
// size keep it deterministic and independent of the face.
void synthesize_tofu(GlyphBitmap& result, std::uint16_t pixel_size) {
    if (result.advance <= 0.0f) {
        result.advance = static_cast<float>(pixel_size) * 0.6f;
    }
    const auto advance = static_cast<std::uint32_t>(result.advance + 0.5f);
    const std::uint32_t width = std::max<std::uint32_t>(3, advance * 4 / 5);
    const std::uint32_t height = std::max<std::uint32_t>(3, pixel_size * 7U / 10U);
    const std::uint32_t stroke = std::max<std::uint32_t>(1, pixel_size / 12U);
    result.width = width;
    result.height = height;
    result.bearing_x = static_cast<std::int32_t>((advance - std::min(advance, width)) / 2);
    result.bearing_y = static_cast<std::int32_t>(height);
    result.coverage.assign(static_cast<std::size_t>(width) * height, 0);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const bool edge =
                x < stroke || y < stroke || x + stroke >= width || y + stroke >= height;
            if (edge) {
                result.coverage[static_cast<std::size_t>(y) * width + x] = 255;
            }
        }
    }
}

} // namespace

GlyphRasterizer::GlyphRasterizer(FontFace face)
    : face_(std::move(face)) {}

std::uint32_t GlyphRasterizer::glyph_index(char32_t codepoint) const {
    if (!face_.valid()) {
        return 0;
    }
    return static_cast<std::uint32_t>(
        FT_Get_Char_Index(face_.state_->face, static_cast<FT_ULong>(codepoint)));
}

GlyphBitmap GlyphRasterizer::rasterize(char32_t codepoint, std::uint16_t pixel_size) const {
    return rasterize_glyph(glyph_index(codepoint), pixel_size);
}

namespace {

// The linear 5-tap filter across subpixels (FreeType's default weights, summing to 256). The
// pinned FreeType is built without its own LCD filtering, and unfiltered thirds of a pixel fringe
// in color and give equal stems different weights depending on where they land.
void filter_lcd(GlyphBitmap& glyph) {
    constexpr std::uint32_t kWeights[5] = {8, 77, 86, 77, 8};
    constexpr std::uint32_t kPad =
        3; // one whole pixel each side holds the filter's two-sample spill
    const std::uint32_t width = glyph.width + 2 * kPad;
    std::vector<std::uint8_t> filtered(static_cast<std::size_t>(width) * glyph.height, 0);
    for (std::uint32_t row = 0; row < glyph.height; ++row) {
        const std::uint8_t* source =
            glyph.coverage.data() + static_cast<std::size_t>(row) * glyph.width;
        std::uint8_t* target = filtered.data() + static_cast<std::size_t>(row) * width;
        for (std::uint32_t column = 0; column < width; ++column) {
            std::uint32_t sum = 0;
            for (std::uint32_t tap = 0; tap < 5; ++tap) {
                // Unsigned wrap puts a sample left of the bitmap out of range too.
                const std::uint32_t sample = column + tap - 2 - kPad;
                if (sample < glyph.width) {
                    sum += kWeights[tap] * source[sample];
                }
            }
            target[column] = static_cast<std::uint8_t>((sum + 128) / 256);
        }
    }
    // Drop a padding pixel the filter left empty, so the quad stays as tight as before.
    const auto empty_pixel = [&](std::uint32_t first) {
        for (std::uint32_t row = 0; row < glyph.height; ++row) {
            const std::uint8_t* pixel =
                filtered.data() + static_cast<std::size_t>(row) * width + first;
            if (pixel[0] != 0 || pixel[1] != 0 || pixel[2] != 0) {
                return false;
            }
        }
        return true;
    };
    const std::uint32_t left = empty_pixel(0) ? 3 : 0;
    const std::uint32_t right = empty_pixel(width - 3) ? 3 : 0;
    const std::uint32_t kept = width - left - right;
    glyph.coverage.assign(static_cast<std::size_t>(kept) * glyph.height, 0);
    for (std::uint32_t row = 0; row < glyph.height; ++row) {
        std::memcpy(glyph.coverage.data() + static_cast<std::size_t>(row) * kept,
                    filtered.data() + static_cast<std::size_t>(row) * width + left, kept);
    }
    glyph.width = kept;
    if (left == 0) {
        --glyph.bearing_x;
    }
}

} // namespace

GlyphBitmap GlyphRasterizer::rasterize_glyph(std::uint32_t glyph_index, std::uint16_t pixel_size,
                                             GlyphHinting hinting, std::uint8_t x_subpixel,
                                             GlyphAaMode aa_mode) const {
    GlyphBitmap result;
    if (!face_.valid() || pixel_size == 0) {
        return result;
    }

    FT_Face face = face_.state_->face;
    if (FT_Set_Pixel_Sizes(face, 0, pixel_size) != 0) {
        return result;
    }

    // A missing codepoint maps to glyph 0 (.notdef), which keeps fallback visible instead of
    // silently dropping the character.
    FT_Int32 load_flags = FT_LOAD_DEFAULT | FT_LOAD_COLOR;
    if (hinting == GlyphHinting::Light) {
        load_flags |= FT_LOAD_TARGET_LIGHT;
    } else if (hinting == GlyphHinting::None) {
        load_flags |= FT_LOAD_NO_HINTING;
    }
    if (FT_Load_Glyph(face, static_cast<FT_UInt>(glyph_index), load_flags) != 0) {
        return result;
    }
    if (x_subpixel > 0 && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
        // 26.6 fixed point: one quarter pixel is 16 units.
        const FT_Pos shift =
            static_cast<FT_Pos>(std::min<std::uint8_t>(x_subpixel, kSubpixelSteps - 1)) *
            (64 / kSubpixelSteps);
        FT_Outline_Translate(&face->glyph->outline, shift, 0);
    }
    // LCD is only meaningful for an outline: FreeType's smooth renderer accepts no other glyph
    // format. A bitmap-strike glyph is rejected here, before the render; a color glyph is still an
    // outline at this point, but FreeType composites its COLR layers into a BGRA bitmap before any
    // renderer runs, so the pixel-mode check below catches it. Both end up as the grayscale/color
    // bitmap with `aa_mode` reporting what was actually produced, rather than a lost glyph.
    const bool lcd = aa_mode == GlyphAaMode::Lcd && face->glyph->format == FT_GLYPH_FORMAT_OUTLINE;
    if (FT_Render_Glyph(face->glyph, lcd ? FT_RENDER_MODE_LCD : FT_RENDER_MODE_NORMAL) != 0) {
        // An LCD render can still fail where a grayscale one would not (a raster overflow, a
        // renderer that declines the mode). Losing the glyph is worse than losing subpixel
        // coverage, so retry grayscale before giving up. The copy below reads the pixel mode the
        // render actually produced, so a successful retry reports Grayscale on its own.
        if (!lcd || FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0) {
            return result;
        }
    }

    const FT_GlyphSlot slot = face->glyph;
    result.advance = static_cast<float>(slot->advance.x) / 64.0f;
    result.bearing_x = slot->bitmap_left;
    result.bearing_y = slot->bitmap_top;

    const FT_Bitmap& bitmap = slot->bitmap;
    if (bitmap.width == 0 || bitmap.rows == 0) {
        if (glyph_index == 0) {
            synthesize_tofu(result, pixel_size);
        }
        return result;
    }
    if (bitmap.pixel_mode == FT_PIXEL_MODE_BGRA) {
        // FreeType composites COLR layers into premultiplied BGRA; the atlas and the shader want
        // straight-alpha RGBA, so convert once here.
        result.width = bitmap.width;
        result.height = bitmap.rows;
        result.color = true;
        result.rgba.resize(static_cast<std::size_t>(result.width) * result.height * 4);
        for (std::uint32_t row = 0; row < result.height; ++row) {
            const std::uint8_t* source =
                bitmap.buffer + static_cast<std::ptrdiff_t>(row) * bitmap.pitch;
            std::uint8_t* destination =
                result.rgba.data() + static_cast<std::size_t>(row) * result.width * 4;
            for (std::uint32_t column = 0; column < result.width; ++column) {
                const std::uint32_t alpha = source[column * 4 + 3];
                const auto straight = [alpha](std::uint8_t value) {
                    return static_cast<std::uint8_t>(
                        alpha == 0
                            ? 0
                            : std::min<std::uint32_t>(255, (value * 255U + alpha / 2) / alpha));
                };
                destination[column * 4 + 0] = straight(source[column * 4 + 2]);
                destination[column * 4 + 1] = straight(source[column * 4 + 1]);
                destination[column * 4 + 2] = straight(source[column * 4 + 0]);
                destination[column * 4 + 3] = static_cast<std::uint8_t>(alpha);
            }
        }
        return result;
    }
    // The atlas stores 8-bit coverage; hinted grayscale is the deterministic default. LCD coverage
    // arrives as FT_PIXEL_MODE_LCD, which is the same one-byte-per-sample layout, three samples per
    // pixel, so the copy below is shared and only the width differs.
    if (bitmap.pixel_mode != FT_PIXEL_MODE_GRAY && bitmap.pixel_mode != FT_PIXEL_MODE_LCD) {
        return result;
    }

    result.width = bitmap.width;
    result.height = bitmap.rows;
    result.aa_mode =
        bitmap.pixel_mode == FT_PIXEL_MODE_LCD ? GlyphAaMode::Lcd : GlyphAaMode::Grayscale;
    result.coverage.resize(static_cast<std::size_t>(result.width) * result.height);
    for (std::uint32_t row = 0; row < result.height; ++row) {
        std::memcpy(result.coverage.data() + static_cast<std::size_t>(row) * result.width,
                    bitmap.buffer + static_cast<std::ptrdiff_t>(row) * bitmap.pitch, result.width);
    }
    if (result.aa_mode == GlyphAaMode::Lcd) {
        filter_lcd(result);
    }
    return result;
}

} // namespace tessera::ui::text
