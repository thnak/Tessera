// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

// Responsive image source selection (#1299 decisions 4 and 5). An `Image` may carry several
// candidate sources; the runtime keeps them all and picks the smallest one that covers the display
// box at the current device pixel ratio, then falls back to the next matching candidate when the
// chosen one fails to load or decode.
//
// **Why a pure header with no PaintData type here.** The selector is the part of #1299 where the
// arithmetic and the fallback ordering live, and it is worth testing on its own before a payload
// carries it. It takes plain candidate values, so the paint pass, a preview and a future compiler
// all call the same two functions and cannot disagree on which candidate wins.
//
// The rule reduces every candidate to one comparable number, its **effective density** -- how many
// source pixels it provides per display pixel -- and picks the smallest density that meets the
// device scale:
// - an `x` descriptor is the density directly (`2x` = 2); a candidate with no descriptor is `1x`;
// - a `w` descriptor is an intrinsic pixel width shown against a layout width of `sizes_px` CSS px,
//   so its density is `w / sizes_px` (`sizes_px` defaults to the display box width when the author
//   gave no `sizes`).
// A candidate matches its `media` (a boolean the caller evaluated with the stylesheet engine, so
// this module has no CSS dependency) and has a non-empty `src`. Ties pick the earlier candidate, so
// a generated list is deterministic. Mixing `x` and `w` in one list is not meaningful in HTML and
// the compiler rejects it; the selector still behaves (it just compares densities).
//
// Chosen densities below the device scale are preferred; if none reaches it, the largest available
// density is used (a browser never leaves the box empty for a short srcset, and neither do we).

namespace tessera::ui::paint {

// The explicit upper bound a responsive `Image` may carry. Bounded so the payload's candidate array
// is a fixed inline array, not a heap allocation on a hot path; a compiler that emits more is an
// error at build time, not a silent drop.
inline constexpr std::size_t kMaxImageSources = 8;

// One candidate source: an asset name or (later) a URL, its descriptor and its media query.
struct ImageSourceCandidate {
    std::string_view src; // asset name now; a URL when #1300 lands
    // Exactly one descriptor is used: `x` when non-zero (`1x`, `2x`, ...), else `w`; a candidate
    // with both zero is `1x`. The compiler validates that a source fixes at most one.
    float x = 0.0f;
    std::uint32_t w = 0;
    // The candidate's `media` query (`<source media="(min-width: 800px)">`), evaluated by the paint
    // pass with the stylesheet engine's `@media` evaluator so CSS and source selection agree on
    // breakpoints (docs/specs/jsx-intrinsics-v1/html-aliases.md section 5.1). Empty means the
    // candidate always matches. The flag is `resolve_image_source_media`'s answer and is not
    // authored: a candidate that carries a query and was never resolved contributes nothing to the
    // selection (`image_source_media_matches`), because drawing a wide-source query at a narrow
    // window would be worse than drawing the fallback.
    std::string_view media;
    bool media_matches = false;
    // The priority group this candidate belongs to (`<picture>`: one group per `<source>` in
    // source order, then the `<img>` fallback as the last group). HTML picks the **first** group
    // whose `media` matches and then chooses within it, so a matching wide `<source>` beats the
    // `<img>` fallback at any density -- competing all candidates by density would wrongly pick
    // the fallback's `2x` over a wide source's `1x`. A plain `srcSet` (or a single `src`) is one
    // group and every candidate is 0, which is what makes the ungrouped path unchanged. Groups are
    // contiguous: every candidate of group `g` sits before any candidate of group `g + 1`.
    std::uint8_t group = 0;

    bool operator==(const ImageSourceCandidate& other) const noexcept {
        return src == other.src && x == other.x && w == other.w && media == other.media &&
               media_matches == other.media_matches && group == other.group;
    }
};

// The explicit upper bound of priority groups a `ResponseSources` may carry: `<picture>`'s
// `<source>` elements plus the trailing `<img>`, bounded for the same reason as the candidate cap.
inline constexpr std::size_t kMaxImageSourceGroups = 8;

// The identity of a resolved candidate for the paint cache's key: which asset, and whether its
// `media` matched. An image whose selection changed from one candidate to another must not replay a
// record made for the other, and the payload's own `operator==` cannot see the answer because
// `media_matches` is a per-frame resolution, not payload state. A hash of 0 means "no responsive
// list", so the key's default (0) is the single-asset case, which every pre-#1299 node is.
[[nodiscard]] inline std::uint64_t image_source_selection_hash(const ImageSourceCandidate* selected,
                                                               bool responsive) noexcept {
    if (!responsive) {
        return 0;
    }
    std::uint64_t seed = 1469598103934665603ull; // the FNV-1a offset basis
    if (selected == nullptr) {
        // A responsive node that resolved to nothing: distinct from "" and from any real candidate.
        return seed * 1099511628211ull;
    }
    const auto fold = [](std::uint64_t state, std::string_view text) {
        for (const char c : text) {
            state ^= static_cast<unsigned char>(c);
            state *= 1099511628211ull;
        }
        return state;
    };
    seed = fold(seed, selected->src);
    seed ^= selected->media_matches ? 0x9e3779b97f4a7c15ull : 0x517cc1b727220a95ull;
    seed *= 1099511628211ull;
    return fold(seed, selected->media);
}

// The fixed, inline candidate list a responsive `Image` carries (#1299 decision 4: "all candidates
// are kept"). A plain aggregate with no heap allocation, so a `PaintImageStyle` copy stays cheap
// and the payload size is a compile-time constant; `count == 0` means the node has one source
// (`PaintImageStyle::asset`), which is every project that does not use `sources`.
struct ResponseSources {
    ImageSourceCandidate candidates[kMaxImageSources]{};
    std::uint8_t count = 0;
    // The authored `sizes` attribute of each priority group, indexed by `candidate.group`. In
    // `<picture>` a `<source>` has its own `sizes` distinct from the `<img>` fallback's, so the
    // width a `w` descriptor is measured against is per group, not per list. A plain `srcSet` has
    // one group and reads `group_sizes[0]`. Only `w` descriptors use it: it is the layout width a
    // candidate's `w` is compared against, so a 400px intrinsic image shown at 200 CSS px is
    // density 2. Empty means "no `sizes`": the display box width is what `w` is measured against
    // (the HTML default).
    std::string_view group_sizes[kMaxImageSourceGroups];

    [[nodiscard]] bool empty() const noexcept {
        return count == 0;
    }
    [[nodiscard]] const ImageSourceCandidate* data() const noexcept {
        return candidates;
    }
    [[nodiscard]] std::size_t size() const noexcept {
        return count;
    }

    bool operator==(const ResponseSources& other) const noexcept {
        if (count != other.count) {
            return false;
        }
        for (std::size_t index = 0; index < count; ++index) {
            if (!(candidates[index] == other.candidates[index])) {
                return false;
            }
        }
        // Every slot is compared: an unused group is empty in both lists, so this is exactly the
        // used groups plus a constant tail.
        for (std::size_t group = 0; group < kMaxImageSourceGroups; ++group) {
            if (group_sizes[group] != other.group_sizes[group]) {
                return false;
            }
        }
        return true;
    }
};

// Whether the candidate's conditions hold: a non-empty `src`, and either no `media` query or a
// resolved, matching one. A candidate that carries a query but was never resolved (`media` set,
// `media_matches` false) does not match; `resolve_image_source_media` is the only thing that turns
// a query into an answer, so a caller that forgets it paints the fallback rather than a wide source
// at a narrow window.
[[nodiscard]] constexpr bool image_source_matches(const ImageSourceCandidate& candidate) noexcept {
    return !candidate.src.empty() && (candidate.media.empty() || candidate.media_matches);
}

// The candidate's effective density (source pixels per display pixel), or 0 when it cannot be
// computed (empty `src`, or a `w` candidate with no usable width to compare against).
[[nodiscard]] inline float image_source_density(const ImageSourceCandidate& candidate,
                                                float display_px) noexcept {
    if (candidate.w != 0) {
        const float layout_px = display_px > 0.0f ? display_px : 1.0f;
        return static_cast<float>(candidate.w) / layout_px;
    }
    return candidate.x > 0.0f ? candidate.x : 1.0f;
}

// The density winner within one contiguous run of candidates, `[begin, end)`: the smallest matching
// density that covers `device_scale`, else the largest matching density, else null. This is the
// selection rule unchanged; grouping only decides *which run* competes.
[[nodiscard]] inline const ImageSourceCandidate*
select_density_within(const ImageSourceCandidate* candidates, std::size_t begin, std::size_t end,
                      float layout_px, float device_scale) noexcept {
    const ImageSourceCandidate* best_covering = nullptr;
    float best_covering_density = 0.0f;
    const ImageSourceCandidate* best_any = nullptr;
    float best_any_density = 0.0f;
    for (std::size_t index = begin; index < end; ++index) {
        const ImageSourceCandidate& candidate = candidates[index];
        if (!image_source_matches(candidate)) {
            continue;
        }
        const float density = image_source_density(candidate, layout_px);
        if (density <= 0.0f) {
            continue;
        }
        if (best_any == nullptr || density > best_any_density) {
            best_any = &candidate;
            best_any_density = density;
        }
        if (density >= device_scale &&
            (best_covering == nullptr || density < best_covering_density)) {
            best_covering = &candidate;
            best_covering_density = density;
        }
    }
    return best_covering != nullptr ? best_covering : best_any;
}

// The candidate the runtime should draw: the density winner of the **first priority group that has
// a match**. HTML's `<picture>` picks the first `<source>` whose `media` matches and then chooses
// the file within it; the `<img>` fallback is the last group, tried only when no `<source>`
// matched. Competing every candidate by density instead would let the fallback's `2x` win over a
// wide source's `1x`, which is the bug grouping exists to prevent.
//
// `group_layout_px[g]` is the width group `g`'s `w` descriptors are measured against: a `<source
// sizes>` differs from the `<img sizes>`, so the width is resolved per group against the media
// snapshot by the caller (`image_sizes_width`, in `image_media.hpp`, because this header has no CSS
// dependency). A group with no `sizes` passes its display-box width here.
[[nodiscard]] inline const ImageSourceCandidate*
select_image_source(const ImageSourceCandidate* candidates, std::size_t count,
                    const float* group_layout_px, float device_scale) noexcept {
    std::size_t begin = 0;
    while (begin < count) {
        const std::uint8_t group = candidates[begin].group;
        std::size_t end = begin + 1;
        while (end < count && candidates[end].group == group) {
            ++end;
        }
        const float layout_px = group_layout_px[group];
        if (const ImageSourceCandidate* chosen =
                select_density_within(candidates, begin, end, layout_px, device_scale);
            chosen != nullptr) {
            return chosen;
        }
        begin = end;
    }
    return nullptr;
}

// The ungrouped form (one `srcSet`, or a single `src`): every group measures against the same
// `layout_px`, so a list whose candidates all carry `group == 0` selects exactly as the flat
// density rule did before groups existed.
[[nodiscard]] inline const ImageSourceCandidate*
select_image_source(const ImageSourceCandidate* candidates, std::size_t count, float layout_px,
                    float device_scale) noexcept {
    float widths[kMaxImageSourceGroups];
    for (float& width : widths) {
        width = layout_px;
    }
    return select_image_source(candidates, count, widths, device_scale);
}

// The `sizes` text of the candidate's group (`ResponseSources::group_sizes`), or empty when the
// list carries none for that group. Kept here so the resolver and the selector agree on which
// authored `sizes` a candidate reads.
[[nodiscard]] inline std::string_view image_source_group_sizes(const std::string_view* group_sizes,
                                                               std::uint8_t group) noexcept {
    return group < kMaxImageSourceGroups ? group_sizes[group] : std::string_view{};
}

// The index of the next candidate to try after the candidate at `failed` failed, skipping any
// candidate whose media does not match or whose `src` is empty. Returns `count` when the chain is
// exhausted, which is when the caller reports `onError` (decision 5: `onError` only after every
// matching source failed).
//
// `failed` is the 0-based index of the candidate that just failed. To begin at the first candidate
// (before anything has failed) pass `kImageSourceStart`.
inline constexpr std::size_t kImageSourceStart = static_cast<std::size_t>(-1);
[[nodiscard]] inline std::size_t next_image_source_after(const ImageSourceCandidate* candidates,
                                                         std::size_t count,
                                                         std::size_t failed) noexcept {
    const std::size_t begin = failed == kImageSourceStart ? 0 : failed + 1;
    for (std::size_t index = begin; index < count; ++index) {
        if (image_source_matches(candidates[index])) {
            return index;
        }
    }
    return count;
}

} // namespace tessera::ui::paint
