// SPDX-License-Identifier: MIT

// Responsive image source selection (#1299 decisions 4 and 5). The runtime keeps every candidate
// and picks the smallest density that covers the device scale, then falls back to the next matching
// candidate on failure. This test pins the selection arithmetic (x and w descriptors, the 1x
// default, the no-covering fallback to the largest), the media skip, and the fallback-chain order
// that ends in `count` (the caller's `onError` trigger).

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/image_source.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::paint::image_source_density;
using tessera::ui::paint::ImageSourceCandidate;
using tessera::ui::paint::next_image_source_after;
using tessera::ui::paint::select_image_source;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_src(const ImageSourceCandidate* chosen, std::string_view expected,
               std::string_view message) {
    if (chosen == nullptr) {
        tessera::testing::err() << "FAIL: " << message << " (no candidate chosen)\n";
        ++failures;
        return;
    }
    if (chosen->src != expected) {
        tessera::testing::err() << "FAIL: " << message << " (chose " << chosen->src << ", expected "
                                << expected << ")\n";
        ++failures;
    }
}

void test_density() {
    const ImageSourceCandidate one_x{"a.png", 0.0f, 0, "", true};
    const ImageSourceCandidate two_x{"a@2x.png", 2.0f, 0, "", true};
    const ImageSourceCandidate w{"a-w.png", 0.0f, 800, "", true};
    check(image_source_density(one_x, 400.0f) == 1.0f, "no descriptor is 1x");
    check(image_source_density(two_x, 400.0f) == 2.0f, "2x is density 2");
    check(image_source_density(w, 400.0f) == 2.0f, "w=800 on a 400px box is density 2");
}

void test_x_selection() {
    const ImageSourceCandidate candidates[] = {
        {"one.png", 1.0f, 0, "", true},
        {"two.png", 2.0f, 0, "", true},
        {"three.png", 3.0f, 0, "", true},
    };
    check_src(select_image_source(candidates, 3, 400.0f, 1.0f), "one.png", "DPR 1 picks 1x");
    check_src(select_image_source(candidates, 3, 400.0f, 2.0f), "two.png", "DPR 2 picks 2x");
    check_src(select_image_source(candidates, 3, 400.0f, 2.5f), "three.png",
              "DPR 2.5 picks the 3x that covers it");
    check_src(select_image_source(candidates, 3, 400.0f, 1.5f), "two.png",
              "DPR 1.5 picks the smallest covering (2x, not 1x)");
}

void test_default_is_1x() {
    // A single source with no descriptor behaves as 1x and is chosen at any DPR (nothing larger to
    // cover with), so the plain-source path is unchanged.
    const ImageSourceCandidate plain[] = {{"only.png", 0.0f, 0, "", true}};
    check_src(select_image_source(plain, 1, 400.0f, 3.0f), "only.png",
              "a lone 1x source is chosen even at DPR 3");
}

void test_w_selection() {
    // A 400 CSS px box: w=400 is density 1, w=800 density 2, w=1200 density 3.
    const ImageSourceCandidate candidates[] = {
        {"small.png", 0.0f, 400, "", true},
        {"mid.png", 0.0f, 800, "", true},
        {"large.png", 0.0f, 1200, "", true},
    };
    check_src(select_image_source(candidates, 3, 400.0f, 1.0f), "small.png", "DPR 1 picks w=400");
    check_src(select_image_source(candidates, 3, 400.0f, 2.0f), "mid.png", "DPR 2 picks w=800");
    check_src(select_image_source(candidates, 3, 600.0f, 2.0f), "large.png",
              "a wider box shifts the density (600px box: w=1200 is 2x)");
}

void test_group_priority() {
    // `<picture>`: the first `<source>` whose media matches wins outright, and density only
    // decides among that group's own files. A flat density race would pick the fallback's 2x over
    // the matching source's 1x; grouping must not.
    const ImageSourceCandidate grouped[] = {
        {"wide.png", 1.0f, 0, "", true, 0},     // group 0: the matching <source>
        {"fallback.png", 2.0f, 0, "", true, 1}, // group 1: the <img> fallback
    };
    check_src(select_image_source(grouped, 2, 400.0f, 2.0f), "wide.png",
              "the first matching group wins even though the fallback has a denser file");

    // When the first group does not match, the next group competes.
    const ImageSourceCandidate skipped[] = {
        {"wide.png", 1.0f, 0, "(min-width: 800px)", false, 0},
        {"fallback.png", 2.0f, 0, "", true, 1},
    };
    check_src(select_image_source(skipped, 2, 400.0f, 2.0f), "fallback.png",
              "an unmatched leading group is skipped and the fallback is used");

    // Within a matching group the density rule still applies: the smallest covering file.
    const ImageSourceCandidate within[] = {
        {"g0-1x.png", 1.0f, 0, "", true, 0},
        {"g0-2x.png", 2.0f, 0, "", true, 0},
        {"g1-3x.png", 3.0f, 0, "", true, 1},
    };
    check_src(select_image_source(within, 3, 400.0f, 1.0f), "g0-1x.png",
              "DPR 1 picks the first group's 1x, not the later group's 3x");
    check_src(select_image_source(within, 3, 400.0f, 2.0f), "g0-2x.png",
              "DPR 2 picks the first group's 2x, never crossing into group 1");
}

void test_group_per_width() {
    // Each group measures `w` against its own resolved width: the `<source sizes>` and the
    // `<img sizes>` differ, so the same 800w file is density 2 for one group and 1 for another.
    const ImageSourceCandidate candidates[] = {
        {"src-800.png", 0.0f, 800, "", true, 0}, // group 0 measures against 400px -> density 2
        {"img-800.png", 0.0f, 800, "", true, 1}, // group 1 measures against 800px -> density 1
    };
    float widths[tessera::ui::paint::kMaxImageSourceGroups] = {};
    widths[0] = 400.0f;
    widths[1] = 800.0f;
    check_src(select_image_source(candidates, 2, widths, 1.0f), "src-800.png",
              "DPR 1: group 0's 800w is density 2 against 400px, so it covers");
    // Make group 0 not cover at DPR 3 (density 2 < 3) and group 1 cover (density 1 < 3): the
    // selector still stays in group 0 because it has a match, and takes its largest file.
    check_src(select_image_source(candidates, 2, widths, 3.0f), "src-800.png",
              "group 0 still wins at DPR 3 (its largest file), never the later group");
}

void test_media_skip() {
    const ImageSourceCandidate candidates[] = {
        {"wide.png", 2.0f, 0, "(min-width: 800px)", false}, // media does not match
        {"narrow.png", 1.0f, 0, "", true},
    };
    check_src(select_image_source(candidates, 2, 400.0f, 2.0f), "narrow.png",
              "a non-matching media candidate is skipped even when its density fits");
}

void test_no_covering_uses_largest() {
    const ImageSourceCandidate candidates[] = {
        {"one.png", 1.0f, 0, "", true},
        {"two.png", 2.0f, 0, "", true},
    };
    check_src(select_image_source(candidates, 2, 400.0f, 4.0f), "two.png",
              "with nothing covering DPR 4, the largest density is used");
}

void test_nothing_matches() {
    const ImageSourceCandidate candidates[] = {{"a.png", 1.0f, 0, "(min-width: 800px)", false}};
    check(select_image_source(candidates, 1, 400.0f, 1.0f) == nullptr,
          "no matching candidate selects nothing");
    check(select_image_source(nullptr, 0, 400.0f, 1.0f) == nullptr,
          "an empty list selects nothing");
}

void test_fallback_chain() {
    const ImageSourceCandidate candidates[] = {
        {"one.png", 1.0f, 0, "", true},
        {"two.png", 2.0f, 0, "", true},                    // first pick at DPR 2
        {"off.png", 2.0f, 0, "(min-width: 800px)", false}, // media does not match: skipped
        {"three.png", 3.0f, 0, "", true},
    };
    const ImageSourceCandidate* chosen = select_image_source(candidates, 4, 400.0f, 2.0f);
    check_src(chosen, "two.png", "DPR 2 picks 2x");
    const std::size_t failed_index = static_cast<std::size_t>(chosen - candidates);
    const std::size_t next = next_image_source_after(candidates, 4, failed_index);
    check(next == 3, "the fallback skips the non-matching candidate");
    check(next_image_source_after(candidates, 4, next) == 4,
          "the chain ends in count (the onError trigger)");
}

void test_fallback_from_start() {
    const ImageSourceCandidate candidates[] = {
        {"off.png", 1.0f, 0, "(min-width: 800px)", false},
        {"on.png", 1.0f, 0, "", true},
    };
    check(next_image_source_after(candidates, 2, tessera::ui::paint::kImageSourceStart) == 1,
          "starting the chain skips the non-matching leading candidate");
}

void test_fallback_skips_empty() {
    const ImageSourceCandidate candidates[] = {
        {"", 1.0f, 0, "", true},
        {"real.png", 1.0f, 0, "", true},
    };
    check(next_image_source_after(candidates, 2, 0) == 1,
          "an empty src is skipped by the fallback");
}

void test_unresolved_media_does_not_match() {
    // A candidate that carries a query but was never resolved (media set, media_matches false)
    // must not be drawn: drawing a wide-source query at a narrow window would be worse than the
    // fallback. Only `resolve_image_source_media` turns a query into an answer.
    const ImageSourceCandidate candidates[] = {
        {"wide.png", 2.0f, 0, "(min-width: 800px)", false}, // authored, never resolved
        {"narrow.png", 1.0f, 0, "", true},                  // unconditional fallback
    };
    check_src(select_image_source(candidates, 2, 400.0f, 2.0f), "narrow.png",
              "an unresolved media query is not selected");
    check(next_image_source_after(candidates, 2, 0) == 1,
          "an unresolved media query is not a fallback");
}

void test_empty_media_always_matches() {
    // A candidate with no query matches whatever its stale `media_matches` says; the flag only
    // governs a candidate whose query was evaluated.
    const ImageSourceCandidate candidates[] = {{"a.png", 1.0f, 0, "", false}};
    check_src(select_image_source(candidates, 1, 400.0f, 1.0f), "a.png",
              "a candidate with no media matches even with a stale false flag");
}

} // namespace

int main() {
    test_density();
    test_x_selection();
    test_default_is_1x();
    test_w_selection();
    test_group_priority();
    test_group_per_width();
    test_media_skip();
    test_no_covering_uses_largest();
    test_nothing_matches();
    test_fallback_chain();
    test_fallback_from_start();
    test_fallback_skips_empty();
    test_unresolved_media_does_not_match();
    test_empty_media_always_matches();
    if (failures != 0) {
        tessera::testing::err() << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "image source selection tests passed\n";
    return 0;
}
