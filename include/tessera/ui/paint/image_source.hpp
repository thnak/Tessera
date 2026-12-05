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

    bool operator==(const ImageSourceCandidate& other) const noexcept {
        return src == other.src && x == other.x && w == other.w && media == other.media &&
               media_matches == other.media_matches;
    }
};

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
    // The authored `sizes` attribute (HTML `img sizes`), e.g. `"(min-width: 800px) 50vw, 100vw"`.
    // Only meaningful for `w` descriptors: the layout width a candidate's `w` is compared against,
    // so a 400px intrinsic image shown at 200 CSS px is density 2. Empty means "no `sizes`": the
    // display box width is what `w` is measured against (the HTML default). It lives on the list,
    // not the candidate, because `sizes` describes the box once, not each file.
    std::string_view sizes;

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
        if (count != other.count || sizes != other.sizes) {
            return false;
        }
        for (std::size_t index = 0; index < count; ++index) {
            if (!(candidates[index] == other.candidates[index])) {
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

// The candidate the runtime should draw: the smallest matching density that covers `device_scale`,
// or the largest matching density when none covers it, or null when no candidate matches at all.
// `layout_px` is the width a `w` descriptor is measured against (`sizes` or the display box).
[[nodiscard]] inline const ImageSourceCandidate*
select_image_source(const ImageSourceCandidate* candidates, std::size_t count, float layout_px,
                    float device_scale) noexcept {
    const ImageSourceCandidate* best_covering = nullptr;
    float best_covering_density = 0.0f;
    const ImageSourceCandidate* best_any = nullptr;
    float best_any_density = 0.0f;
    for (std::size_t index = 0; index < count; ++index) {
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
