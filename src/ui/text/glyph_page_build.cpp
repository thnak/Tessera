// SPDX-License-Identifier: MIT
//
// The build-time half of the glyph page (glyph_page.hpp). A separate translation unit so an app
// that only reads a page links none of it.

#include "glyph_page_format.hpp"
#include "render/text_quad.hpp"
#include "tessera/ui/scale/aa_policy.hpp"
#include "tessera/ui/scale/render_scale.hpp"
#include "tessera/ui/text/glyph_page.hpp"
#include "tessera/ui/text/harfbuzz_shaper.hpp"

#include <algorithm>
#include <bit>

namespace tessera::ui::text {
namespace {

template<typename T> void put(std::vector<std::uint8_t>& out, T value) {
    const auto bits = static_cast<std::uint64_t>(value);
    for (std::size_t i = 0; i < sizeof(T); ++i) {
        out.push_back(static_cast<std::uint8_t>(bits >> (8U * i)));
    }
}

// The next code point of `text` from `at`; a malformed sequence consumes one byte and yields 0.
char32_t next_code_point(std::string_view text, std::size_t& at) {
    const auto lead = static_cast<unsigned char>(text[at++]);
    if (lead < 0x80U) {
        return lead;
    }
    const int extra = lead >= 0xF0U ? 3 : lead >= 0xE0U ? 2 : lead >= 0xC0U ? 1 : 0;
    if (extra == 0 || lead >= 0xF8U) {
        return 0;
    }
    char32_t value = lead & (0x3FU >> static_cast<unsigned>(extra));
    for (int i = 0; i < extra; ++i) {
        if (at >= text.size() || (static_cast<unsigned char>(text[at]) & 0xC0U) != 0x80U) {
            return 0;
        }
        value = (value << 6U) | (static_cast<unsigned char>(text[at++]) & 0x3FU);
    }
    return value;
}

std::vector<std::uint32_t> glyph_ids(const GlyphRasterizer& rasterizer, std::string_view text) {
    std::vector<std::uint32_t> ids;
    for (std::size_t at = 0; at < text.size();) {
        const char32_t code_point = next_code_point(text, at);
        if (code_point >= 0x20) {
            ids.push_back(rasterizer.glyph_index(code_point));
        }
    }
    // Line by line: a shaped run never crosses a line break.
    const HarfBuzzShaper shaper(rasterizer.face());
    for (std::size_t start = 0; start < text.size();) {
        std::size_t end = text.find('\n', start);
        end = end == std::string_view::npos ? text.size() : end;
        for (const Glyph& glyph :
             shaper.shape(text.substr(start, end - start), TextStyle{}).glyphs) {
            ids.push_back(glyph.id);
        }
        start = end + 1;
    }
    std::ranges::sort(ids);
    const auto repeated = std::ranges::unique(ids);
    ids.erase(repeated.begin(), repeated.end());
    std::erase(ids, 0U); // .notdef: the face does not cover that character
    return ids;
}

} // namespace

std::vector<std::uint8_t> build_glyph_page(std::span<GlyphRasterizer* const> rasterizers,
                                           const GlyphPageRequest& request) {
    if (rasterizers.empty() || rasterizers.size() > 255 || request.text.empty() ||
        request.css_sizes.empty() || request.render_scales.empty()) {
        return {};
    }
    std::vector<float> scales;
    for (const float wanted : request.render_scales) {
        scales.push_back(scale::quantize_render_scale(wanted));
    }
    std::ranges::sort(scales);
    const auto repeated = std::ranges::unique(scales);
    scales.erase(repeated.begin(), repeated.end());

    std::vector<std::vector<std::uint32_t>> ids;
    for (const GlyphRasterizer* rasterizer : rasterizers) {
        ids.push_back(glyph_ids(*rasterizer, request.text));
    }

    const std::size_t modes = request.lcd ? 2 : 1;
    std::vector<std::uint8_t> out;
    put(out, detail::kGlyphPageMagic);
    put(out, detail::kGlyphPageVersion);
    put(out, freetype_version());
    put(out, static_cast<std::uint8_t>(rasterizers.size()));
    put(out, static_cast<std::uint8_t>(scales.size() * modes));
    put(out, std::uint16_t{0});
    for (const GlyphRasterizer* rasterizer : rasterizers) {
        put(out, rasterizer->face().identity());
    }

    std::size_t total = 0;
    for (const float render_scale : scales) {
        // The window's own policy, so the page holds the hinting and glyph origins it asks for.
        scale::AaFacts facts;
        facts.render_scale = render_scale;
        const scale::AaPolicy policy = scale::resolve_aa_policy(facts, scale::AaConfig{});
        const GlyphHinting hinting =
            policy.hinting == scale::TextHinting::Light  ? GlyphHinting::Light
            : policy.hinting == scale::TextHinting::None ? GlyphHinting::None
                                                         : GlyphHinting::Font;
        const std::uint8_t subpixels = policy.subpixel_position ? kSubpixelSteps : 1;
        for (std::size_t mode = 0; mode < modes; ++mode) {
            const GlyphAaMode aa_mode = mode == 0 ? GlyphAaMode::Grayscale : GlyphAaMode::Lcd;
            put(out, static_cast<std::uint8_t>(scale::render_scale_index(render_scale)));
            put(out, static_cast<std::uint8_t>(hinting));
            put(out, static_cast<std::uint8_t>(aa_mode));
            put(out, std::uint8_t{0});
            std::size_t glyphs = 0;
            for (const std::vector<std::uint32_t>& face_ids : ids) {
                glyphs += face_ids.size();
            }
            const std::size_t count = glyphs * request.css_sizes.size() * subpixels;
            total += count;
            if (total > kMaxGlyphPageRecords) {
                return {};
            }
            put(out, static_cast<std::uint32_t>(count));
            for (std::size_t face = 0; face < rasterizers.size(); ++face) {
                for (const std::uint16_t css_size : request.css_sizes) {
                    const std::uint16_t size = detail::device_pixel_size(css_size, render_scale);
                    for (const std::uint32_t glyph : ids[face]) {
                        for (std::uint8_t x = 0; x < subpixels; ++x) {
                            const GlyphBitmap bitmap = rasterizers[face]->rasterize_glyph(
                                glyph, size, hinting, x, aa_mode);
                            std::uint8_t flags = 0;
                            flags |= bitmap.color ? detail::kGlyphPageColor : 0U;
                            flags |=
                                bitmap.aa_mode == GlyphAaMode::Lcd ? detail::kGlyphPageLcd : 0U;
                            put(out, static_cast<std::uint16_t>(face));
                            put(out, size);
                            put(out, glyph);
                            put(out, x);
                            put(out, flags);
                            put(out, static_cast<std::uint16_t>(bitmap.width));
                            put(out, static_cast<std::uint16_t>(bitmap.height));
                            put(out, static_cast<std::int16_t>(bitmap.bearing_x));
                            put(out, static_cast<std::int16_t>(bitmap.bearing_y));
                            put(out, std::bit_cast<std::uint32_t>(bitmap.advance));
                            const auto& pixels = bitmap.color ? bitmap.rgba : bitmap.coverage;
                            out.insert(out.end(), pixels.begin(), pixels.end());
                        }
                    }
                }
            }
        }
    }
    return out;
}

} // namespace tessera::ui::text
