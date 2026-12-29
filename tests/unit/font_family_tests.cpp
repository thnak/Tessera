// SPDX-License-Identifier: MIT
//
// CSS `font-family` face selection (V-01): list interning, the family a list picks, weight matching
// inside it, per-cluster fallback, and that layout, paint metrics and their caches agree per
// family. argv: Plex Regular, Plex Bold, Phudu ExtraBold, Plex Mono Regular, Noto Sans Hebrew.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_family.hpp"
#include "tessera/ui/text/font_text_measurer.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"
#include "tessera/ui/text/weighted_shaper.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::ui::paint::FontPaintTextMetrics;
using tessera::ui::text::FontFace;
using tessera::ui::text::FontFamilyId;
using tessera::ui::text::FontTextMeasurer;
using tessera::ui::text::intern_font_families;
using tessera::ui::text::normalize_font_family_name;
using tessera::ui::text::resolve_font_families;
using tessera::ui::text::ShapedRun;
using tessera::ui::text::TextConstraints;
using tessera::ui::text::TextStyle;
using tessera::ui::text::WeightedShaper;

constexpr std::size_t kRegular = 0;
constexpr std::size_t kBold = 1;
constexpr std::size_t kPhudu = 2;
constexpr std::size_t kMono = 3;
constexpr std::size_t kHebrew = 4;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "font_family: " << message << "\n";
    }
    return condition;
}

TextStyle styled(const char* families, int weight) {
    TextStyle style;
    style.font_size = 20.0f;
    style.font_weight = weight;
    style.font_family = intern_font_families(families);
    return style;
}

bool every_glyph_uses(const ShapedRun& run, std::size_t face) {
    return !run.glyphs.empty() &&
           std::all_of(run.glyphs.begin(), run.glyphs.end(),
                       [face](const auto& glyph) { return glyph.face == face; });
}

bool interning() {
    const FontFamilyId a = intern_font_families("\"IBM  Plex Sans\", serif");
    const FontFamilyId b = intern_font_families("ibm plex sans ,  SERIF");
    bool ok = expect(a == b && a.value != 0, "equal lists share an id");
    ok = expect(intern_font_families("Phudu") != a, "another list has another id") && ok;
    ok = expect(intern_font_families("  ,  ").value == 0, "an empty list is id 0") && ok;
    ok = expect(resolve_font_families(a).size() == 2 &&
                    resolve_font_families(a)[0] == "ibm plex sans",
                "names are normalized") &&
         ok;
    ok = expect(normalize_font_family_name("'A, B'") == "a, b", "quotes are removed") && ok;
    ok = expect(resolve_font_families(intern_font_families("'A, B', C")).size() == 2,
                "a quoted comma stays in its name") &&
         ok;
    ok = expect(resolve_font_families(FontFamilyId{}).empty(), "id 0 has no names") && ok;

    tessera::ui::style::ComputedStyle computed;
    computed.set("font-family", "Phudu, sans-serif");
    ok = expect(tessera::ui::text::text_style_from(computed).font_family ==
                    intern_font_families("phudu,sans-serif"),
                "the computed style carries the list") &&
         ok;
    return ok;
}

bool selection(const std::vector<FontFace>& faces) {
    const WeightedShaper shaper(faces);
    const auto index = [&shaper](const char* families, int weight) {
        return shaper.index_for(styled(families, weight));
    };
    bool ok = expect(index("", 400) == kRegular, "no family is the primary face's");
    ok = expect(index("", 700) == kBold, "weight picks inside the default family") && ok;
    ok = expect(index("", 800) == kBold, "another family never serves the default weight") && ok;
    ok = expect(index("Phudu", 700) == kPhudu, "a named family at 700 is its own face") && ok;
    ok = expect(index("\"IBM Plex Sans\"", 700) == kBold, "a second family at 700 is its own") && ok;
    ok = expect(index("Nope, phudu, IBM Plex Sans", 400) == kPhudu, "first loaded name wins") && ok;
    ok = expect(index("Nope, sans-serif", 700) == kBold, "an unknown list is the default") && ok;
    ok = expect(index("monospace", 400) == kMono, "monospace is a fixed-pitch face") && ok;

    const ShapedRun phudu = shaper.shape("Voyage", styled("Phudu", 700));
    const ShapedRun plex = shaper.shape("Voyage", styled("IBM Plex Sans", 700));
    ok = expect(every_glyph_uses(phudu, kPhudu), "Phudu draws Phudu glyphs") && ok;
    ok = expect(every_glyph_uses(plex, kBold), "Plex draws Plex glyphs") && ok;
    ok = expect(phudu.advance != plex.advance, "the two families measure differently") && ok;

    // The Hebrew face has no Latin letters: they fall through the list, then to the default.
    const ShapedRun mixed = shaper.shape("ab \xD7\x90", styled("Noto Sans Hebrew, Phudu", 400));
    ok = expect(mixed.missing_glyphs == 0, "fallback leaves no missing glyph") && ok;
    ok = expect(std::any_of(mixed.glyphs.begin(), mixed.glyphs.end(),
                            [](const auto& g) { return g.face == kPhudu; }) &&
                    std::any_of(mixed.glyphs.begin(), mixed.glyphs.end(),
                                [](const auto& g) { return g.face == kHebrew; }),
                "each cluster takes the first face of the list that covers it") &&
         ok;
    const ShapedRun to_default = shaper.shape("ab", styled("Noto Sans Hebrew", 400));
    ok = expect(every_glyph_uses(to_default, kRegular), "then the default family") && ok;
    return ok;
}

bool layout_and_paint_agree(const std::vector<FontFace>& faces) {
    const auto shared = std::make_shared<FontTextMeasurer>(faces);
    const FontTextMeasurer& measurer = *shared;
    const FontPaintTextMetrics paint(faces, 1);
    TextConstraints open;
    open.wrap = false;
    TextConstraints narrow;
    narrow.max_width = 90.0f;
    tessera::ui::text::TextMeasureCache cache(shared);
    bool ok = true;
    const std::string text = "Destinations of the far west";
    // Twice, alternating, so a cache keyed without the family would answer with the other one.
    for (int round = 0; round < 2; ++round) {
        for (const char* family : {"Phudu", "IBM Plex Sans", "monospace"}) {
            const TextStyle style = styled(family, 700);
            const FontTextMeasurer cold(faces);
            for (const TextConstraints& constraints : {open, narrow}) {
                const auto expected = cold.measure(text, style, constraints);
                const auto measured = measurer.measure(text, style, constraints);
                const auto painted = paint.layout(text, style, constraints);
                const auto cached = cache.measure(text, style, constraints);
                ok = expect(measured.width == expected.width && painted.width == expected.width &&
                                painted.height == expected.height &&
                                cached.width == expected.width,
                            "layout, paint and the caches agree per family") &&
                     ok;
            }
            const WeightedShaper shaper(faces);
            ok = expect(paint.advance(text, style) == shaper.shape(text, style).advance,
                        "the paint advance is the shaped advance") &&
                 ok;
        }
    }
    ok = expect(measurer.measure(text, styled("Phudu", 700), open).width !=
                    measurer.measure(text, styled("IBM Plex Sans", 700), open).width,
                "two families at 700 differ") &&
         ok;
    return ok;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 6) {
        tessera::testing::err() << "usage: font_family_tests <5 fonts>\n";
        return 2;
    }
    std::vector<FontFace> faces;
    for (int i = 1; i < 6; ++i) {
        auto face = FontFace::load_from_file(argv[i]);
        if (!face) {
            tessera::testing::err() << "font_family: cannot load " << argv[i] << "\n";
            return 2;
        }
        faces.push_back(*face);
    }
    bool ok = interning();
    ok = selection(faces) && ok;
    ok = layout_and_paint_agree(faces) && ok;
    if (ok) {
        tessera::testing::out() << "font_family: ok\n";
    }
    return ok ? 0 : 1;
}
