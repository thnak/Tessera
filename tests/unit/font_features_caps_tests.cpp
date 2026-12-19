// SPDX-License-Identifier: MIT
//
// Font-variant caps/position at the real shaper (issue #998, docs/design/text.md section 3.1):
// NotoSans has `smcp`/`c2sc` only, so petite/unicase/titling fall back to plain glyphs.
// Deterministic. Split from font_features_tests.cpp at the source-size cap.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/paint/text_layout_cache.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_features.hpp"
#include "tessera/ui/text/harfbuzz_shaper.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"
#include "tessera/ui/text/text_shaper.hpp"

#include <cstddef>
#include <memory>
#include <string>

namespace {

using namespace tessera::ui::text;
using tessera::ui::style::ComputedStyle;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "font_features: " << message << "\n";
        ++failures;
    }
}

void test_caps_shaper(const char* path) {
    const auto face = FontFace::load_from_file(path);
    if (!face) {
        check(false, "fixture font loads for caps shaping");
        return;
    }
    const HarfBuzzShaper shaper(*face);
    const auto caps_style = [](const char* caps) {
        ComputedStyle computed;
        computed.set("font-size", "100px");
        computed.set("font-variant-caps", caps);
        return text_style_from(computed);
    };
    const ShapedRun plain = shaper.shape("abcAB", TextStyle{.font_size = 100.0f});
    const ShapedRun normal = shaper.shape("abcAB", caps_style("normal"));
    bool normal_same =
        normal.advance == plain.advance && normal.glyphs.size() == plain.glyphs.size();
    for (std::size_t i = 0; normal_same && i < plain.glyphs.size(); ++i) {
        normal_same = normal.glyphs[i].id == plain.glyphs[i].id &&
                      normal.glyphs[i].advance == plain.glyphs[i].advance;
    }
    check(normal_same, "caps normal is byte-identical to no variant");

    const ShapedRun small = shaper.shape("abcAB", caps_style("small-caps"));
    check(small.glyphs.size() == 5 && small.glyphs[0].id != plain.glyphs[0].id &&
              small.glyphs[1].id != plain.glyphs[1].id && small.glyphs[2].id != plain.glyphs[2].id,
          "small-caps substitutes the lowercase glyphs through smcp");
    check(small.glyphs[3].id == plain.glyphs[3].id && small.glyphs[4].id == plain.glyphs[4].id &&
              small.glyphs[3].advance == plain.glyphs[3].advance &&
              small.glyphs[4].advance == plain.glyphs[4].advance,
          "small-caps leaves capitals alone (no c2sc)");

    const ShapedRun all_small = shaper.shape("abcAB", caps_style("all-small-caps"));
    check(all_small.glyphs.size() == 5 && all_small.glyphs[3].id == small.glyphs[0].id &&
              all_small.glyphs[4].id == small.glyphs[1].id,
          "all-small-caps converts capitals through c2sc onto the smcp glyphs");
    check(all_small.advance < small.advance && small.advance < plain.advance,
          "all-small-caps narrows past small-caps, which narrows past plain");

    for (const char* keyword : {"petite-caps", "all-petite-caps", "unicase", "titling-caps"}) {
        const ShapedRun run = shaper.shape("abcAB", caps_style(keyword));
        bool same = run.glyphs.size() == plain.glyphs.size() && run.advance == plain.advance;
        for (std::size_t i = 0; same && i < plain.glyphs.size(); ++i) {
            same = run.glyphs[i].id == plain.glyphs[i].id;
        }
        check(same, std::string(keyword) +
                        " falls back to the plain glyphs on a face without pcap/c2pc/unic/titl");
    }

    ComputedStyle overridden; // raw settings win (CSS Fonts 4 section 6.12)
    overridden.set("font-size", "100px");
    overridden.set("font-variant-caps", "all-small-caps");
    overridden.set("font-feature-settings", "'smcp' 0, 'c2sc' 0");
    const ShapedRun raw_off = shaper.shape("abcAB", text_style_from(overridden));
    check(raw_off.advance == plain.advance && raw_off.glyphs[0].id == plain.glyphs[0].id,
          "font-feature-settings off wins over font-variant-caps");

    const auto position_style = [](const char* position) {
        ComputedStyle computed;
        computed.set("font-size", "100px");
        computed.set("font-variant-position", position);
        return text_style_from(computed);
    };
    const ShapedRun digits = shaper.shape("12", TextStyle{.font_size = 100.0f});
    const ShapedRun sub = shaper.shape("12", position_style("sub"));
    const ShapedRun super = shaper.shape("12", position_style("super"));
    check(sub.glyphs.size() == 2 && sub.glyphs[0].id != digits.glyphs[0].id &&
              super.glyphs.size() == 2 && super.glyphs[0].id != digits.glyphs[0].id &&
              sub.glyphs[0].id != super.glyphs[0].id && sub.advance < digits.advance &&
              super.advance < digits.advance,
          "font-variant-position sub/super reach the shaper through text_style_from");
}

} // namespace

int main(int argc, char** argv) {
    if (argc > 1) {
        test_caps_shaper(argv[1]);
    } else {
        check(false, "missing font path");
    }
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "font_features_caps: ok\n";
    return 0;
}
