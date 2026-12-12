// SPDX-License-Identifier: MIT
//
// Weight-aware face selection (issue #973): the weight a font file declares, CSS weight matching
// over the loaded faces, the shaper picking a face per run (`Glyph::face` is the index the
// renderer rasterizes with), and the layout/paint measurers following the same choice so a bold
// label is as wide as the bold glyphs drawn. argv[1] is Plex Sans Regular, argv[2] Bold, argv[3]
// SemiBold.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_features.hpp"
#include "tessera/ui/text/font_text_measurer.hpp"
#include "tessera/ui/text/text_shaper.hpp"
#include "tessera/ui/text/weighted_shaper.hpp"

#include <array>
#include <string>
#include <vector>

namespace {

using tessera::ui::text::font_feature_tag;
using tessera::ui::text::FontFace;
using tessera::ui::text::FontFeatureRange;
using tessera::ui::text::FontTextMeasurer;
using tessera::ui::text::match_font_weight;
using tessera::ui::text::ShapedRun;
using tessera::ui::text::TextConstraints;
using tessera::ui::text::TextShaper;
using tessera::ui::text::TextStyle;
using tessera::ui::text::WeightedShaper;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "weighted_shaper: " << message << "\n";
    }
    return condition;
}

FontFace load(const char* path) {
    auto face = FontFace::load_from_file(path);
    if (!face) {
        tessera::testing::err() << "weighted_shaper: cannot load " << path << ": "
                                << face.error().message << "\n";
        return {};
    }
    return *face;
}

TextStyle styled(int weight) {
    TextStyle style;
    style.font_size = 16.0f;
    style.font_weight = weight;
    return style;
}

bool matching_follows_css() {
    const std::array<int, 2> regular_bold = {400, 700};
    const std::array<int, 3> with_semi = {400, 700, 600};
    const std::array<int, 1> only_regular = {400};
    const std::array<int, 2> light_bold = {300, 700};
    bool ok = expect(match_font_weight(regular_bold, 400) == 0, "400 is the regular face");
    ok = expect(match_font_weight(regular_bold, 700) == 1, "700 is the bold face") && ok;
    ok = expect(match_font_weight(regular_bold, 0) == 0, "an unset weight is 400") && ok;
    ok = expect(match_font_weight(regular_bold, 500) == 0, "500 prefers lighter over 700") && ok;
    ok = expect(match_font_weight(regular_bold, 600) == 1, "600 goes heavier first") && ok;
    ok = expect(match_font_weight(regular_bold, 100) == 0, "100 goes lighter then heavier") && ok;
    ok = expect(match_font_weight(with_semi, 600) == 2, "an exact 600 wins") && ok;
    ok = expect(match_font_weight(with_semi, 800) == 1, "800 falls back to the heaviest") && ok;
    ok = expect(match_font_weight(only_regular, 700) == 0, "a lone face serves every weight") && ok;
    ok = expect(match_font_weight(light_bold, 400) == 0, "400 with only 300 and 700 takes 300") &&
         ok;
    ok = expect(match_font_weight({}, 400) == 0, "an empty set is index 0") && ok;
    return ok;
}

bool declared_weights(const FontFace& regular, const FontFace& bold, const FontFace& semi) {
    bool ok = expect(regular.weight() == 400, "regular declares 400");
    ok = expect(bold.weight() == 700, "bold declares 700") && ok;
    ok = expect(semi.weight() == 600, "semibold declares 600") && ok;
    ok = expect(FontFace{}.weight() == 400, "an invalid face reports 400") && ok;
    return ok;
}

bool shaper_picks_the_face(const FontFace& regular, const FontFace& bold) {
    const WeightedShaper shaper({regular, bold});
    const auto normal = shaper.shape("Label", styled(400));
    const auto heavy = shaper.shape("Label", styled(700));
    bool ok = expect(shaper.size() == 2, "two faces");
    ok = expect(!normal.glyphs.empty() && normal.glyphs.size() == heavy.glyphs.size(),
                "same glyph count") &&
         ok;
    for (const auto& glyph : normal.glyphs) {
        ok = expect(glyph.face == 0, "weight 400 draws with face 0") && ok;
    }
    for (const auto& glyph : heavy.glyphs) {
        ok = expect(glyph.face == 1, "weight 700 draws with face 1") && ok;
    }
    ok = expect(heavy.advance > normal.advance, "bold text is wider than regular") && ok;

    const WeightedShaper single({regular});
    const auto one = single.shape("Label", styled(700));
    ok = expect(one.advance == normal.advance, "a single face ignores the weight") && ok;
    return ok;
}

bool measurers_follow_the_face(const FontFace& regular, const FontFace& bold) {
    const FontTextMeasurer family(std::vector<FontFace>{regular, bold});
    const FontTextMeasurer single(regular);
    TextConstraints constraints;
    constraints.wrap = false;
    const float normal = family.measure("Save changes", styled(400), constraints).width;
    const float heavy = family.measure("Save changes", styled(700), constraints).width;
    bool ok = expect(heavy > normal, "layout measures bold wider");
    ok = expect(single.measure("Save changes", styled(700), constraints).width == normal,
                "one face measures every weight alike") &&
         ok;

    const tessera::ui::paint::FontPaintTextMetrics paint(std::vector<FontFace>{regular, bold}, 1);
    ok = expect(paint.layout("Save changes", styled(700), constraints).width == heavy,
                "paint layout equals the measurer for bold") &&
         ok;
    ok = expect(paint.layout("Save changes", styled(400), constraints).width == normal,
                "paint layout equals the measurer for regular") &&
         ok;
    ok = expect(paint.advance("Save changes", styled(700)) >
                    paint.advance("Save changes", styled(400)),
                "paint advances bold wider") &&
         ok;
    return ok;
}

// The paint source keeps layouts and advances (#1260): a repeat answers from the cache and must be
// exactly what a source with a cold cache computes, for every style field that changes a line.
bool paint_cache_matches_cold(const FontFace& regular, const FontFace& bold) {
    using tessera::ui::paint::FontPaintTextMetrics;
    const FontPaintTextMetrics warm(std::vector<FontFace>{regular, bold}, 1);
    std::vector<TextStyle> styles;
    for (const int weight : {400, 700}) {
        for (const float size : {12.0f, 16.0f}) {
            TextStyle style = styled(weight);
            style.font_size = size;
            styles.push_back(style);
        }
    }
    TextStyle spaced = styled(400);
    spaced.letter_spacing = 1.0f;
    styles.push_back(spaced);
    TextStyle indented = styled(400);
    indented.first_line_indent = 12.0f;
    styles.push_back(indented);
    TextStyle upper = styled(400);
    upper.text_transform = tessera::ui::text::TextTransform::Uppercase;
    styles.push_back(upper);
    TextStyle words = styled(400);
    words.word_spacing = 3.0f;
    styles.push_back(words);

    bool ok = true;
    const std::string text = "Save the changes before closing the window";
    for (const float width : {60.0f, 140.0f, 1000.0f}) {
        TextConstraints constraints;
        constraints.max_width = width;
        for (int round = 0; round < 3; ++round) {
            for (const TextStyle& style : styles) {
                const FontPaintTextMetrics cold(std::vector<FontFace>{regular, bold}, 1);
                const auto expected = cold.layout(text, style, constraints);
                const auto got = warm.layout(text, style, constraints);
                bool same = got.lines.size() == expected.lines.size() &&
                            got.width == expected.width && got.height == expected.height &&
                            got.baseline == expected.baseline;
                for (std::size_t i = 0; same && i < got.lines.size(); ++i) {
                    same = got.lines[i].width == expected.lines[i].width &&
                           got.lines[i].begin == expected.lines[i].begin &&
                           got.lines[i].end == expected.lines[i].end &&
                           got.lines[i].indent == expected.lines[i].indent;
                }
                ok = expect(same, "a cached layout equals a cold one") && ok;
                ok = expect(warm.advance(text, style) == cold.advance(text, style),
                            "a cached advance equals a cold one") &&
                     ok;
            }
        }
    }

    // Past the capacity the oldest entries go; what comes back is still the cold answer.
    TextConstraints open;
    const auto first_cold = warm.layout("entry 0", styles[0], open);
    for (int i = 1; i < 5000; ++i) {
        (void)warm.layout("entry " + std::to_string(i), styles[0], open);
    }
    ok = expect(warm.layout("entry 0", styles[0], open).width == first_cold.width,
                "an evicted layout is recomputed unchanged") &&
         ok;
    return ok;
}

bool same_run(const ShapedRun& a, const ShapedRun& b) {
    bool same = a.advance == b.advance && a.ascent == b.ascent && a.descent == b.descent &&
                a.right_to_left == b.right_to_left && a.missing_glyphs == b.missing_glyphs &&
                a.glyphs.size() == b.glyphs.size();
    for (std::size_t i = 0; same && i < a.glyphs.size(); ++i) {
        same = a.glyphs[i].id == b.glyphs[i].id && a.glyphs[i].cluster == b.glyphs[i].cluster &&
               a.glyphs[i].face == b.glyphs[i].face && a.glyphs[i].advance == b.glyphs[i].advance &&
               a.glyphs[i].x_offset == b.glyphs[i].x_offset &&
               a.glyphs[i].y_offset == b.glyphs[i].y_offset;
    }
    return same;
}

// Per-range features (#1011): the base default, the weighted forwarding, and the face index the
// ranged path stamps. Plex has `zero` (slashed zero substitutes the glyph), which is the ranged
// probe here; Noto's `tnum` advance probe lives in the font_features test.
bool ranges_forward_through_the_weighted_shaper(const FontFace& regular, const FontFace& bold) {
    bool ok = true;
    const WeightedShaper shaper({regular, bold});
    const TextShaper& base = shaper;

    const FontFeatureRange slashed_first{0, 1, {font_feature_tag('z', 'e', 'r', 'o'), 1}};
    for (const int weight : {400, 700}) {
        const TextStyle style = styled(weight);
        const ShapedRun plain = shaper.shape("00", style);
        const ShapedRun ranged = shaper.shape_with_ranges("00", style, {&slashed_first, 1});
        const ShapedRun via_base = base.shape_with_ranges("00", style, {&slashed_first, 1});
        ok = expect(plain.glyphs.size() == 2 && ranged.glyphs.size() == 2,
                    "two zero glyphs with and without a range") &&
             ok;
        ok = expect(ranged.glyphs[0].id != plain.glyphs[0].id,
                    "the ranged `zero` slashes only the first zero") &&
             ok;
        ok = expect(ranged.glyphs[1].id == plain.glyphs[1].id,
                    "the zero outside the range is untouched") &&
             ok;
        const std::uint16_t face = static_cast<std::uint16_t>(weight == 700 ? 1 : 0);
        ok = expect(ranged.glyphs[0].face == face && ranged.glyphs[1].face == face,
                    "the ranged path stamps the picked face") &&
             ok;
        ok = expect(same_run(via_base, ranged), "the base virtual reaches the weighted override") &&
             ok;
        // An empty range list is exactly the plain shape, on both entry points.
        ok = expect(same_run(shaper.shape_with_ranges("00", style, {}), plain) &&
                        same_run(base.shape_with_ranges("00", style, {}), plain),
                    "no ranges shapes exactly like shape()") &&
             ok;
    }
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        tessera::testing::err() << "usage: weighted_shaper_tests <regular> <bold> <semibold>\n";
        return 2;
    }
    const FontFace regular = load(argv[1]);
    const FontFace bold = load(argv[2]);
    const FontFace semi = load(argv[3]);
    if (!regular || !bold || !semi) {
        return 2;
    }
    bool ok = matching_follows_css();
    ok = declared_weights(regular, bold, semi) && ok;
    ok = shaper_picks_the_face(regular, bold) && ok;
    ok = measurers_follow_the_face(regular, bold) && ok;
    ok = ranges_forward_through_the_weighted_shaper(regular, bold) && ok;
    ok = paint_cache_matches_cold(regular, bold) && ok;
    if (ok) {
        tessera::testing::out() << "weighted_shaper: ok\n";
    }
    return ok ? 0 : 1;
}
