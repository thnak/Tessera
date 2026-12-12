// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/text/font_features.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace tessera::ui::text {

// One byte range of a paragraph that shapes with a different OpenType feature set than the
// paragraph's own: the feature half of an inline span (`<span style="font-variant-numeric:
// tabular-nums">`, issue #1031). Offsets address the same bytes a PaintSpan holds, so layout and
// paint split a paragraph at the same boundaries.
struct TextFeatureRun {
    std::uint32_t begin = 0;
    std::uint32_t end = 0;
    FontFeaturesId features{};

    friend constexpr bool operator==(const TextFeatureRun&, const TextFeatureRun&) = default;
};

// A process-wide handle to an immutable feature-run table, so a TextStyle carries 4 bytes instead
// of the table and every cache key compares it exactly (the TextSizeRunsId pattern). 0 means "no
// runs": every byte of the paragraph uses TextStyle::features. Equal tables share one id. The table
// holds at most kMaxInternedTextFeatureRuns distinct tables; past that a new table interns as 0
// (the spans keep the paragraph's features) instead of growing without bound. Interning is
// thread-safe.
struct TextFeatureRunsId {
    std::uint32_t value = 0;

    friend constexpr bool operator==(TextFeatureRunsId, TextFeatureRunsId) = default;
    friend constexpr auto operator<=>(TextFeatureRunsId, TextFeatureRunsId) = default;
};

inline constexpr std::size_t kMaxInternedTextFeatureRuns = 256;

// The runs must be sorted and disjoint; an empty or out-of-order run is dropped. Returns 0 when
// nothing is left. Unlike size runs a range may carry id 0 (a span that resets an inherited
// feature), so a caller that only wants overrides filters equal-to-base runs itself
// (`feature_runs_from_spans`).
[[nodiscard]] TextFeatureRunsId intern_text_feature_runs(std::span<const TextFeatureRun> runs);

// The table behind an id, stable for the life of the process. An unknown id (including 0) resolves
// to an empty span.
[[nodiscard]] std::span<const TextFeatureRun> resolve_text_feature_runs(TextFeatureRunsId id);

// One inline span's resolved feature set over the byte range it covers. The layout pass and the
// paint pass both build their table from this, so the two measure and draw the same glyphs.
struct SpanFontFeatures {
    std::size_t begin = 0;
    std::size_t end = 0;
    FontFeaturesId features{};
};

// Interns the spans whose feature set differs from `base_features` (the paragraph's own). Spans
// must be in source order. Returns 0 when every span matches the paragraph, which keeps the common
// no-feature paragraph on the byte-identical plain path.
[[nodiscard]] TextFeatureRunsId feature_runs_from_spans(std::span<const SpanFontFeatures> spans,
                                                        FontFeaturesId base_features);

// The features in effect at `offset`: the run covering it, else `fallback` (the paragraph's
// features). A run may legitimately resolve to id 0.
[[nodiscard]] FontFeaturesId text_feature_run_features(std::span<const TextFeatureRun> runs,
                                                       std::size_t offset, FontFeaturesId fallback);

} // namespace tessera::ui::text
