// SPDX-License-Identifier: MIT
//
// Per-span OpenType feature runs (issue #1031): the intern table, the wrap splitting a measured run
// at a feature boundary and shaping each piece with that run's features, the cache key including
// the table, and a named `@font-feature-values` alternate reaching `text_style_from` without
// poisoning its style-only derived cache. Deterministic: a tracking measure callback, no font
// files.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/text/text_feature_runs.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::ui::text;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::FontFeatureValuesTable;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "text_feature_runs: " << message << "\n";
        ++failures;
    }
}

std::uint32_t value_of(FontFeaturesId id, const char (&t)[5]) {
    const FontFeatures features = resolve_font_features(id);
    const std::uint32_t tag = font_feature_tag(t[0], t[1], t[2], t[3]);
    for (std::size_t i = 0; i < features.count; ++i) {
        if (features.items[i].tag == tag) {
            return features.items[i].value;
        }
    }
    return 0xFFFFFFFFU;
}

FontFeaturesId zero_feature() {
    FontFeatures features;
    features.set(font_feature_tag('z', 'e', 'r', 'o'), 1);
    return intern_font_features(features);
}

void test_intern_and_lookup() {
    const FontFeaturesId zero = zero_feature();
    const std::array<TextFeatureRun, 2> runs{TextFeatureRun{2, 4, zero},
                                             TextFeatureRun{6, 8, FontFeaturesId{}}};
    const TextFeatureRunsId first = intern_text_feature_runs(runs);
    check(first.value != 0, "a non-empty table gets an id");
    check(intern_text_feature_runs(runs) == first, "equal tables share one id");
    check(resolve_text_feature_runs(first).size() == 2, "the table resolves");
    const auto resolved = resolve_text_feature_runs(first);
    check(text_feature_run_features(resolved, 3, FontFeaturesId{}) == zero,
          "a run overrides the fallback");
    check(text_feature_run_features(resolved, 5, zero) == zero, "between runs the fallback wins");
    check(text_feature_run_features(resolved, 7, zero) == FontFeaturesId{},
          "a run may reset to no features");
    check(resolve_text_feature_runs(TextFeatureRunsId{}).empty(), "id 0 has no runs");

    const std::array<TextFeatureRun, 1> empty{TextFeatureRun{4, 4, zero}};
    check(intern_text_feature_runs(empty).value == 0, "an empty run is dropped");
    const std::array<TextFeatureRun, 2> out_of_order{TextFeatureRun{3, 5, zero},
                                                     TextFeatureRun{1, 2, zero}};
    const auto kept = resolve_text_feature_runs(intern_text_feature_runs(out_of_order));
    check(kept.size() == 1 && kept[0].begin == 3, "an out-of-order run is dropped");

    const std::array<SpanFontFeatures, 2> same{SpanFontFeatures{0, 2, zero},
                                               SpanFontFeatures{2, 4, zero}};
    check(feature_runs_from_spans(same, zero).value == 0,
          "spans that match the paragraph add no table");
    const std::array<SpanFontFeatures, 2> mixed{SpanFontFeatures{0, 2, zero},
                                                SpanFontFeatures{2, 4, FontFeaturesId{}}};
    const TextFeatureRunsId from_spans = feature_runs_from_spans(mixed, FontFeaturesId{});
    check(resolve_text_feature_runs(from_spans).size() == 1 &&
              resolve_text_feature_runs(from_spans)[0].begin == 0,
          "only the differing span becomes a run");
}

struct RecordingMeasure {
    mutable std::vector<std::string> pieces;
    mutable std::vector<FontFeaturesId> features;
    FontFeaturesId wide{};
};

float record_advance(std::string_view text, const TextStyle& style, const void* user) {
    const auto* recorder = static_cast<const RecordingMeasure*>(user);
    recorder->pieces.emplace_back(text);
    recorder->features.push_back(style.features);
    // A feature id here is 4 px per byte, the default 8 px, so a wrong split changes the width.
    const float per_byte = style.features == recorder->wide ? 4.0f : 8.0f;
    return static_cast<float>(text.size()) * per_byte;
}

void test_wrap_splits_at_feature_runs() {
    const FontFeaturesId zero = zero_feature();
    RecordingMeasure recorder;
    recorder.wide = zero;
    const std::array<SpanFontFeatures, 1> spans{SpanFontFeatures{3, 6, zero}};
    TextStyle style;
    style.font_size = 16.0f;
    style.feature_runs = feature_runs_from_spans(spans, FontFeaturesId{});
    TextConstraints constraints;
    constraints.wrap = false;
    const TextLayout layout =
        layout_text_measured("aaabbb", style, StubFontMetricsProvider{}.metrics(style), constraints,
                             record_advance, &recorder);
    check(recorder.pieces.size() == 2, "the run is measured in two pieces");
    check(recorder.pieces.size() == 2 && recorder.pieces[0] == "aaa" && recorder.pieces[1] == "bbb",
          "the split is exactly at the span boundary");
    check(recorder.features.size() == 2 && recorder.features[0] == FontFeaturesId{} &&
              recorder.features[1] == zero,
          "only the span piece carries the span features");
    check(std::abs(layout.width - (3 * 8.0f + 3 * 4.0f)) < 0.001f,
          "the line width uses the span's own advance");
}

void test_plain_text_is_unchanged() {
    const TextStyle plain;
    TextStyle with_empty_runs = plain;
    with_empty_runs.feature_runs =
        feature_runs_from_spans(std::span<const SpanFontFeatures>{}, FontFeaturesId{});
    const TextConstraints constraints;
    const FontMetrics metrics = StubFontMetricsProvider{}.metrics(plain);
    const TextLayout a = layout_text("hello world", plain, metrics, constraints);
    const TextLayout b = layout_text("hello world", with_empty_runs, metrics, constraints);
    check(a.lines.size() == b.lines.size() && a.width == b.width && a.height == b.height,
          "no feature runs: the layout is byte-identical to before");
}

class FeatureMeasurer final : public TextMeasurer {
public:
    [[nodiscard]] TextMetrics measure(std::string_view text, const TextStyle& style,
                                      const TextConstraints&) const override {
        TextMetrics metrics;
        metrics.width = static_cast<float>(text.size()) +
                        static_cast<float>(style.feature_runs.value) * 1000.0f;
        metrics.height = 16.0f;
        metrics.line_count = 1;
        return metrics;
    }
};

void test_measure_cache_isolates_the_table() {
    auto measurer = std::make_shared<FeatureMeasurer>();
    TextMeasureCache cache(measurer);
    const std::array<SpanFontFeatures, 1> spans{SpanFontFeatures{1, 2, zero_feature()}};
    TextStyle a;
    TextStyle b = a;
    b.feature_runs = feature_runs_from_spans(spans, FontFeaturesId{});
    check(b.feature_runs.value != 0, "the fixture has a table");
    const TextConstraints constraints;
    const TextMetrics first = cache.measure("ab", a, constraints);
    const TextMetrics second = cache.measure("ab", b, constraints);
    check(first.width != second.width, "the same text with different feature runs is a new entry");
    const std::size_t misses = cache.stats().misses;
    const TextMetrics again = cache.measure("ab", b, constraints);
    check(again.width == second.width && cache.stats().misses == misses,
          "an identical request hits the cache");
}

void test_alias_resolution_does_not_poison_the_cache() {
    FontFeatureValuesTable table;
    table.insert("Inter", tessera::ui::style::FontFeatureValuesKind::Stylistic, "fancy", {2});
    ComputedStyle computed;
    computed.set("font-family", "Inter");
    computed.set("font-variant-alternates", "stylistic(fancy)");

    const TextStyle plain = text_style_from(computed);
    check(value_of(plain.features, "salt") == 0xFFFFFFFFU,
          "without a table a named alternate selects nothing");
    const TextStyle resolved = text_style_from(computed, &table);
    check(value_of(resolved.features, "salt") == 2,
          "the sheet's @font-feature-values table resolves stylistic(fancy) to salt 2");
    const TextStyle plain_again = text_style_from(computed);
    check(plain_again.features == plain.features,
          "the table-resolved features are not stored in the style-only derived cache");
}

void test_feature_runs_intern_overflow_surfaces() {
    const FontFeaturesId zero = zero_feature();
    const auto before = tessera::ui::perf::snapshot();
    TextFeatureRunsId last;
    for (std::uint32_t i = 0; i < kMaxInternedTextFeatureRuns + 1; ++i) {
        const std::uint32_t begin = 100000U + i * 2U;
        const std::array<TextFeatureRun, 1> run{TextFeatureRun{begin, begin + 1U, zero}};
        last = intern_text_feature_runs(run);
    }
    const auto moved = tessera::ui::perf::delta(before, tessera::ui::perf::snapshot());
    check(last.value == 0, "a feature-run table past the cap falls back to paragraph features");
    check(
        moved[static_cast<std::size_t>(tessera::ui::perf::Counter::TextFeatureRunsInternDropped)] >=
            1,
        "an overflowed feature-run intern surfaces through the perf counter");
}

} // namespace

int main() {
    test_intern_and_lookup();
    test_wrap_splits_at_feature_runs();
    test_plain_text_is_unchanged();
    test_measure_cache_isolates_the_table();
    test_alias_resolution_does_not_poison_the_cache();
    // Last: it fills the feature-run intern table on purpose.
    test_feature_runs_intern_overflow_surfaces();
    return failures == 0 ? 0 : 1;
}
