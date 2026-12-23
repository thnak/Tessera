// SPDX-License-Identifier: MIT

// The build-time glyph page (ADR-145 decision 1, issue #1860): seeded glyphs are byte-identical to
// rasterized ones and rasterize nothing on first use; a page for another face, hinting, scale or
// FreeType, or a damaged one, contributes nothing wrong. argv[1] is NotoSans-Regular.ttf, argv[2]
// NotoSansHebrew-Regular.ttf, argv[3] the text file the linked page was built from.

#include "glyph_page_tests_glyph_page.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scale/aa_policy.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/glyph_atlas.hpp"
#include "tessera/ui/text/glyph_page.hpp"
#include "tessera/ui/text/harfbuzz_shaper.hpp"
#include "tessera/ui/text/text_renderer.hpp"
#include "text_vertex_capture_support.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace {

namespace text = tessera::ui::text;
using tessera::testsupport::RecordingDevice;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "glyph_page: " << message << "\n";
    }
    return condition;
}

bool same_glyph(const text::GlyphAtlas& left, const text::GlyphAtlasEntry& a,
                const text::GlyphAtlas& right, const text::GlyphAtlasEntry& b) {
    if (a.has_bitmap != b.has_bitmap || a.width != b.width || a.height != b.height ||
        a.bearing_x != b.bearing_x || a.bearing_y != b.bearing_y || a.advance != b.advance ||
        a.channels != b.channels) {
        return false;
    }
    for (std::uint32_t row = 0; a.has_bitmap && row < a.height; ++row) {
        const auto first = left.page_pixels(a.page).subspan(
            (static_cast<std::size_t>(a.y + row) * left.page_width() + a.x) * 4, a.width * 4);
        const auto second = right.page_pixels(b.page).subspan(
            (static_cast<std::size_t>(b.y + row) * right.page_width() + b.x) * 4, b.width * 4);
        if (!std::ranges::equal(first, second)) {
            return false;
        }
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        tessera::testing::err() << "glyph_page: missing fixtures\n";
        return 1;
    }
    const auto latin = text::FontFace::load_from_file(argv[1]);
    const auto hebrew = text::FontFace::load_from_file(argv[2]);
    std::ifstream stream(argv[3], std::ios::binary);
    const std::string characters{std::istreambuf_iterator<char>(stream), {}};
    if (!expect(latin && hebrew && !characters.empty(), "fixtures load")) {
        return 1;
    }
    bool ok = expect(latin->identity() != hebrew->identity(), "two fonts, two identities");

    text::GlyphRasterizer rasterizer(*latin);
    std::array<text::GlyphRasterizer*, 1> stack{&rasterizer};
    const std::array<std::uint16_t, 2> sizes{14, 16};
    const std::array<float, 2> scales{1.0f, 1.5f};
    text::GlyphPageRequest request;
    request.text = characters;
    request.css_sizes = sizes;
    request.render_scales = scales;
    const std::vector<std::uint8_t> page = text::build_glyph_page(stack, request);
    const auto linked = tessera::glyphs::glyph_page_tests::glyph_page();
    ok &= expect(std::ranges::equal(page, linked),
                 "tessera_prebake_glyphs links the same bytes the builder returns");

    const text::HarfBuzzShaper shaper(*latin);
    const text::ShapedRun run = shaper.shape("Sign in office 0123", text::TextStyle{});

    // Both AA modes: a seeded atlas answers every draw lookup without rasterizing.
    for (const text::GlyphAaMode mode : {text::GlyphAaMode::Grayscale, text::GlyphAaMode::Lcd}) {
        text::GlyphAtlasConfig config{1024, 1024, 2, 1};
        config.hinting = text::GlyphHinting::Light;
        config.aa_mode = mode;
        text::GlyphAtlas seeded(rasterizer, config);
        text::GlyphAtlas rasterized(rasterizer, config);
        ok &= expect(text::seed_glyph_atlas(seeded, linked, 1.0f) > 100, "the page seeds glyphs");
        ok &= expect(seeded.stats().misses == 0, "seeding rasterizes nothing through the atlas");
        for (const text::Glyph& glyph : run.glyphs) {
            for (std::uint8_t x = 0; x < text::kSubpixelSteps; ++x) {
                const text::GlyphAtlasEntry& expected = rasterized.get_glyph(glyph.id, 16, 0, x);
                const text::GlyphAtlasEntry& actual = seeded.get_glyph(glyph.id, 16, 0, x);
                ok &= expect(same_glyph(seeded, actual, rasterized, expected),
                             "a seeded glyph is the rasterized glyph");
            }
        }
        ok &= expect(seeded.stats().misses == 0, "every lookup of the baked text hit");
    }

    // Pages that do not apply seed nothing.
    text::GlyphAtlasConfig light{1024, 1024, 2, 1};
    light.hinting = text::GlyphHinting::Light;
    {
        text::GlyphAtlas font_hinted(rasterizer, {1024, 1024, 2, 1});
        ok &= expect(text::seed_glyph_atlas(font_hinted, linked, 1.0f) == 0, "hinting differs");
        text::GlyphAtlas other_scale(rasterizer, light);
        ok &= expect(text::seed_glyph_atlas(other_scale, linked, 1.25f) == 0, "scale not baked");
        text::GlyphRasterizer other(*hebrew);
        text::GlyphAtlas other_face(other, light);
        ok &= expect(text::seed_glyph_atlas(other_face, linked, 1.0f) == 0, "another font");
        std::vector<std::uint8_t> foreign(page);
        foreign[8] ^= 1U; // FreeType version
        text::GlyphAtlas target(rasterizer, light);
        ok &= expect(text::seed_glyph_atlas(target, foreign, 1.0f) == 0, "another FreeType");
    }

    // Truncation anywhere in the header and first records, and damaged record sizes.
    for (std::size_t length = 0; length < 2048 && length < page.size(); ++length) {
        const std::vector<std::uint8_t> cut(page.begin(),
                                            page.begin() + static_cast<std::ptrdiff_t>(length));
        text::GlyphAtlas target(rasterizer, light);
        ok &= expect(text::seed_glyph_atlas(target, cut, 1.0f) < 32, "a cut page stops early");
    }
    {
        std::vector<std::uint8_t> huge(page);
        const std::size_t first_record = 16 + 8 + 8;
        std::fill_n(huge.begin() + static_cast<std::ptrdiff_t>(first_record + 10), 4,
                    std::uint8_t{0xFF});
        text::GlyphAtlas target(rasterizer, light);
        ok &= expect(text::seed_glyph_atlas(target, huge, 1.0f) == 0, "an oversized record stops");
    }

    // The renderer: the first draw of baked text rasterizes nothing, and again after the window
    // changes scale.
    RecordingDevice device;
    auto target = device.create_render_target({{256, 64}});
    auto white = device.create_texture({{1, 1}});
    auto pipeline = device.create_pipeline({});
    tessera::rendering::gpu::Batched2DRenderer renderer(device, *pipeline, *white);
    text::TextRenderer drawer(device, rasterizer, {1024, 1024, 2, 1});
    drawer.set_glyph_page(linked);
    tessera::ui::scale::AaFacts facts;
    for (const float scale : scales) {
        facts.render_scale = scale;
        drawer.set_aa_policy(tessera::ui::scale::resolve_aa_policy(facts, {}));
        auto commands = device.create_command_list();
        drawer.begin_frame();
        renderer.begin(*commands, *target, tessera::rendering::rhi::RenderTargetDesc{{256, 64}});
        drawer.draw(renderer, run, 4.3f, 40.0f, 16, tessera::rendering::rhi::rgba8(0, 0, 0));
        renderer.end();
        commands->submit();
        ok &= expect(drawer.atlas().stats().hits == run.glyphs.size() &&
                         drawer.atlas().stats().misses == 0,
                     "the first draw of the baked text only hits");
    }
    return ok ? 0 : 1;
}
