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

// One candidate source: an asset name or (later) a URL, its descriptor and its media match.
struct ImageSourceCandidate {
    std::string_view src; // asset name now; a URL when #1300 lands
    // Exactly one descriptor is used: `x` when non-zero (`1x`, `2x`, ...), else `w`; a candidate
    // with both zero is `1x`. The compiler validates that a source fixes at most one.
    float x = 0.0f;
    std::uint32_t w = 0;
    // The `media` query's result, evaluated by the caller (the stylesheet engine). `true` draws
    // this candidate; false skips it. A source with no `media` passes `true`.
    bool media_matches = true;

    bool operator==(const ImageSourceCandidate&) const noexcept = default;
};

// The fixed, inline candidate list a responsive `Image` carries (#1299 decision 4: "all candidates
// are kept"). A plain aggregate with no heap allocation, so a `PaintImageStyle` copy stays cheap
// and the payload size is a compile-time constant; `count == 0` means the node has one source
// (`PaintImageStyle::asset`), which is every project that does not use `sources`.
struct ResponseSources {
    ImageSourceCandidate candidates[kMaxImageSources]{};
    std::uint8_t count = 0;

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
        return true;
    }
};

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
[[nodiscard]] inline const ImageSourceCandidate*
select_image_source(const ImageSourceCandidate* candidates, std::size_t count, float display_px,
                    float device_scale) noexcept {
    const ImageSourceCandidate* best_covering = nullptr;
    float best_covering_density = 0.0f;
    const ImageSourceCandidate* best_any = nullptr;
    float best_any_density = 0.0f;
    for (std::size_t index = 0; index < count; ++index) {
        const ImageSourceCandidate& candidate = candidates[index];
        if (!candidate.media_matches || candidate.src.empty()) {
            continue;
        }
        const float density = image_source_density(candidate, display_px);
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
        if (candidates[index].media_matches && !candidates[index].src.empty()) {
            return index;
        }
    }
    return count;
}

} // namespace tessera::ui::paint
