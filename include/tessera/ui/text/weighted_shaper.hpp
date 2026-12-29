// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/text/fallback_shaper.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_family.hpp"
#include "tessera/ui/text/harfbuzz_shaper.hpp"
#include "tessera/ui/text/text_shaper.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace tessera::ui::text {

// CSS Fonts 4 section 5.2 weight matching over the weights of the loaded faces of one family:
// the index of the face a request for `requested` draws with. An exact weight wins; a request in
// 400..500 tries up to 500 first, then lighter, then heavier; below 400 it tries lighter then
// heavier; above 500 it tries heavier then lighter. The first face wins a tie. `requested <= 0`
// means "unset" and is treated as 400. Returns 0 for an empty set.
[[nodiscard]] std::size_t match_font_weight(std::span<const int> weights, int requested) noexcept;

// Shapes with the face CSS asks for: `TextStyle::font_family` picks a family among the loaded
// faces (the first listed name that is loaded, else the default family, which is the family of the
// first face), then `TextStyle::font_weight` picks the face of that family (a static face per
// weight: no synthetic bold, no variable axes). Generic `monospace` picks the first fixed-pitch
// family; other generic names match only a face of that name. `Glyph::face` is the index of the
// chosen face in the order the faces were given, so a `TextRenderer` built over rasterizers in the
// same order draws each glyph with the face that shaped it, and two families never share an atlas
// key. A cluster the chosen face does not cover falls through the rest of the list, then the
// default family. Not thread-safe, like the faces it owns.
class WeightedShaper final : public TextShaper {
public:
    // At least one valid face; invalid faces are dropped and the order of the rest is kept.
    explicit WeightedShaper(std::vector<FontFace> faces);
    ~WeightedShaper() override;
    WeightedShaper(WeightedShaper&&) noexcept;
    WeightedShaper& operator=(WeightedShaper&&) noexcept;
    WeightedShaper(const WeightedShaper&) = delete;
    WeightedShaper& operator=(const WeightedShaper&) = delete;

    [[nodiscard]] ShapedRun shape(std::string_view utf8, const TextStyle& style) const override;

    // Picks the face exactly as `shape()` does, then forwards the ranges to it (no per-cluster
    // fallback).
    [[nodiscard]] ShapedRun
    shape_with_ranges(std::string_view utf8, const TextStyle& style,
                      std::span<const FontFeatureRange> ranges) const override;

    // The face index `shape` uses for a style; metrics providers use it to stay in step.
    [[nodiscard]] std::size_t index_for(const TextStyle& style) const noexcept;
    // The same for the default family and a CSS weight.
    [[nodiscard]] std::size_t index_for(int weight) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept {
        return shapers_.size();
    }

private:
    struct Family {
        std::string name; // normalized
        std::vector<std::uint16_t> faces;
        std::vector<int> weights; // parallel to `faces`
        bool fixed_pitch = false;
    };
    // The faces one (list, weight) falls through, and the shaper over them.
    struct Chain {
        std::unique_ptr<FallbackShaper> shaper;
        std::vector<std::uint16_t> faces;
    };

    // The loaded family a list name selects, or -1.
    [[nodiscard]] int find_family(const std::string& name) const noexcept;
    // The family a list selects; memoized per id, so a frame resolves each list once.
    [[nodiscard]] std::size_t family_of(FontFamilyId id) const noexcept;
    [[nodiscard]] std::uint16_t face_of(std::size_t family, int weight) const noexcept;
    [[nodiscard]] const Chain& chain_for(FontFamilyId id, int weight) const;

    std::vector<std::unique_ptr<HarfBuzzShaper>> shapers_;
    std::vector<FontFace> faces_;
    std::vector<Family> families_;
    mutable std::array<std::uint16_t, kMaxInternedFontFamilies + 1> memo_{}; // family + 1
    mutable std::map<std::pair<std::uint8_t, int>, Chain> chains_;
};

} // namespace tessera::ui::text
