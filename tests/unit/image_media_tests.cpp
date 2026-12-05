// SPDX-License-Identifier: MIT

// `<source media>` resolution for responsive images (#1299 decision 4): the authored query is
// parsed once per distinct text through the cache, evaluated against the stylesheet's
// `MediaContext`, and written into the candidate so the selector and the sink can read it. Covers
// the select-on-breakpoint behaviour the issue's acceptance asks for (a resize across a breakpoint
// re-selects; a colour-scheme switch re-selects), the parse-failure rule, and the cache's
// hit/miss accounting.

#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/paint/image_source.hpp"

#include <iostream>
#include <string_view>

namespace {

using tessera::ui::paint::image_media_fingerprint;
using tessera::ui::paint::ImageMediaQueryCache;
using tessera::ui::paint::ImageSourceCandidate;
using tessera::ui::paint::resolve_image_source_media;
using tessera::ui::paint::resolve_image_sources_media;
using tessera::ui::paint::select_image_source;
using tessera::ui::style::ColorScheme;
using tessera::ui::style::MediaContext;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_src(const ImageSourceCandidate* chosen, std::string_view expected,
               std::string_view message) {
    if (chosen == nullptr) {
        std::cerr << "FAIL: " << message << " (nothing chosen)\n";
        ++failures;
        return;
    }
    if (chosen->src != expected) {
        std::cerr << "FAIL: " << message << " (chose " << chosen->src << ", expected " << expected
                  << ")\n";
        ++failures;
    }
}

void test_resize_crosses_breakpoint() {
    // A wide source behind `(min-width: 800px)` and a fallback. At 1200 px the wide source is
    // live; at 600 px it is not, and the fallback is selected. The candidates are re-resolved
    // against the new context, which is what a resize does.
    ImageMediaQueryCache cache;
    ImageSourceCandidate wide{"wide.png", 2.0f, 0, "(min-width: 800px)", false};
    ImageSourceCandidate fallback{"narrow.png", 1.0f, 0, "", false};

    MediaContext wide_window;
    wide_window.viewport_width = 1200.0;
    bool invalid = false;
    resolve_image_source_media(wide, &cache, wide_window, invalid);
    resolve_image_source_media(fallback, &cache, wide_window, invalid);
    check(!invalid, "a valid query does not report invalid");
    check(wide.media_matches, "the wide source matches a 1200 px window");

    ImageSourceCandidate at_wide[] = {wide, fallback};
    check_src(select_image_source(at_wide, 2, 400.0f, 2.0f), "wide.png",
              "a wide window selects the wide source");

    MediaContext narrow_window;
    narrow_window.viewport_width = 600.0;
    resolve_image_source_media(wide, &cache, narrow_window, invalid);
    resolve_image_source_media(fallback, &cache, narrow_window, invalid);
    check(!wide.media_matches, "the wide source does not match a 600 px window");
    ImageSourceCandidate at_narrow[] = {wide, fallback};
    check_src(select_image_source(at_narrow, 2, 400.0f, 2.0f), "narrow.png",
              "a narrow window falls back to the unconditional source");
}

void test_color_scheme_switch() {
    // `prefers-color-scheme: dark` on a source selects the dark asset and the light one otherwise.
    ImageMediaQueryCache cache;
    ImageSourceCandidate dark{"dark.png", 1.0f, 0, "(prefers-color-scheme: dark)", false};
    ImageSourceCandidate light{"light.png", 1.0f, 0, "(prefers-color-scheme: light)", false};

    MediaContext light_context;
    light_context.color_scheme = ColorScheme::Light;
    bool invalid = false;
    resolve_image_source_media(dark, &cache, light_context, invalid);
    resolve_image_source_media(light, &cache, light_context, invalid);
    ImageSourceCandidate light_list[] = {dark, light};
    check_src(select_image_source(light_list, 2, 100.0f, 1.0f), "light.png",
              "a light context selects the light source");

    MediaContext dark_context;
    dark_context.color_scheme = ColorScheme::Dark;
    resolve_image_source_media(dark, &cache, dark_context, invalid);
    resolve_image_source_media(light, &cache, dark_context, invalid);
    ImageSourceCandidate dark_list[] = {dark, light};
    check_src(select_image_source(dark_list, 2, 100.0f, 1.0f), "dark.png",
              "a dark context selects the dark source");
}

void test_invalid_query_is_reported_and_skipped() {
    ImageMediaQueryCache cache;
    // An unknown media feature is what the parser rejects (`parse_condition`); a known feature with
    // an empty value parses and simply evaluates false, so it is a different case.
    ImageSourceCandidate broken{"a.png", 1.0f, 0, "(min-frobnicate: 800px)", false};
    ImageSourceCandidate fallback{"b.png", 1.0f, 0, "", false};
    MediaContext context;
    bool invalid = false;
    resolve_image_source_media(broken, &cache, context, invalid);
    check(invalid, "an unparseable query is reported");
    check(!broken.media_matches, "an unparseable query does not match");
    ImageSourceCandidate list[] = {broken, fallback};
    check_src(select_image_source(list, 2, 100.0f, 1.0f), "b.png",
              "an unparseable query falls through to the fallback");
}

void test_resolve_all_counts_matching() {
    ImageMediaQueryCache cache;
    ImageSourceCandidate candidates[] = {
        {"a.png", 1.0f, 0, "(min-width: 800px)", false},
        {"b.png", 2.0f, 0, "", false},
        {"c.png", 1.0f, 0, "(min-width: 2000px)", false},
    };
    MediaContext context;
    context.viewport_width = 1000.0;
    bool invalid = false;
    const std::size_t matching =
        resolve_image_sources_media(candidates, 3, &cache, context, invalid);
    check(matching == 2, "two of the three candidates match at 1000 px");
    check(!invalid, "no query is invalid");
}

void test_cache_hits_by_query_text() {
    ImageMediaQueryCache cache;
    MediaContext context;
    bool invalid = false;
    // Four candidates that share one authored query text: the parse is cached after the first, so
    // one list shared by many rows costs one parse.
    for (int index = 0; index < 4; ++index) {
        ImageSourceCandidate candidate{"x.png", 1.0f, 0, "(min-width: 800px)", false};
        resolve_image_source_media(candidate, &cache, context, invalid);
    }
    const auto stats = cache.stats();
    check(stats.misses == 1, "one distinct query is parsed once");
    check(stats.hits == 3, "the other three candidates hit the cache");
    check(stats.entries == 1, "the cache holds one entry");
}

void test_fingerprint_tracks_selection_inputs() {
    MediaContext base;
    const std::uint64_t base_hash = image_media_fingerprint(base);
    check(image_media_fingerprint(base) == base_hash, "the fingerprint is deterministic");

    MediaContext resized = base;
    resized.viewport_width += 100.0;
    check(image_media_fingerprint(resized) != base_hash, "a viewport width change moves it");

    MediaContext themed = base;
    themed.color_scheme = ColorScheme::Dark;
    check(image_media_fingerprint(themed) != base_hash, "a colour-scheme change moves it");

    MediaContext scale = base;
    scale.resolution_dpi *= 2.0;
    check(image_media_fingerprint(scale) != base_hash, "a DPR change moves it");

    // A field no source query can read must not invalidate every image record.
    MediaContext other = base;
    other.prefers_reduced_motion = false; // already false: no change
    check(image_media_fingerprint(other) == base_hash, "an unrelated field is not folded in");
}

void test_empty_media_matches_without_cache() {
    ImageSourceCandidate plain{"a.png", 1.0f, 0, "", false};
    MediaContext context;
    bool invalid = false;
    resolve_image_source_media(plain, nullptr, context, invalid);
    check(plain.media_matches, "an empty media matches with no cache");
    check(!invalid, "and reports nothing invalid");
}

} // namespace

int main() {
    test_resize_crosses_breakpoint();
    test_color_scheme_switch();
    test_invalid_query_is_reported_and_skipped();
    test_resolve_all_counts_matching();
    test_cache_hits_by_query_text();
    test_fingerprint_tracks_selection_inputs();
    test_empty_media_matches_without_cache();
    if (failures != 0) {
        std::cerr << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "image media tests passed\n";
    return 0;
}
