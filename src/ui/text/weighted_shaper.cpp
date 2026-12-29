// SPDX-License-Identifier: MIT

#include "tessera/ui/text/weighted_shaper.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::text {
namespace {

// The first index whose weight is the closest one inside [low, high] in the given direction:
// ascending picks the smallest weight >= from, descending the largest weight <= from.
std::size_t closest(std::span<const int> weights, int from, bool ascending, bool& found) noexcept {
    std::size_t best = 0;
    found = false;
    for (std::size_t i = 0; i < weights.size(); ++i) {
        const int w = weights[i];
        if (ascending ? w < from : w > from) {
            continue;
        }
        if (!found || (ascending ? w < weights[best] : w > weights[best])) {
            best = i;
            found = true;
        }
    }
    return best;
}

} // namespace

std::size_t match_font_weight(std::span<const int> weights, int requested) noexcept {
    if (weights.empty()) {
        return 0;
    }
    const int want = requested > 0 ? requested : 400;
    bool found = false;
    std::size_t index = closest(weights, want, true, found);
    if (found && weights[index] == want) {
        return index;
    }
    if (want >= 400 && want <= 500) {
        // Heavier faces up to 500 first, then lighter, then everything heavier than 500.
        std::size_t up = closest(weights, want, true, found);
        if (found && weights[up] <= 500) {
            return up;
        }
        const std::size_t down = closest(weights, want, false, found);
        if (found) {
            return down;
        }
        return closest(weights, want, true, found);
    }
    if (want < 400) {
        const std::size_t down = closest(weights, want, false, found);
        if (found) {
            return down;
        }
        return closest(weights, want, true, found);
    }
    const std::size_t up = closest(weights, want, true, found);
    if (found) {
        return up;
    }
    return closest(weights, want, false, found);
}

WeightedShaper::WeightedShaper(std::vector<FontFace> faces) {
    for (FontFace& face : faces) {
        if (!face.valid()) {
            continue;
        }
        std::string name = normalize_font_family_name(face.family_name());
        std::size_t family = 0;
        while (family < families_.size() && families_[family].name != name) {
            ++family;
        }
        if (family == families_.size()) {
            families_.push_back(Family{std::move(name), {}, {}, face.fixed_pitch()});
        }
        families_[family].faces.push_back(static_cast<std::uint16_t>(shapers_.size()));
        families_[family].weights.push_back(face.weight());
        faces_.push_back(face);
        shapers_.push_back(std::make_unique<HarfBuzzShaper>(std::move(face)));
    }
}

WeightedShaper::~WeightedShaper() = default;
WeightedShaper::WeightedShaper(WeightedShaper&&) noexcept = default;
WeightedShaper& WeightedShaper::operator=(WeightedShaper&&) noexcept = default;

int WeightedShaper::find_family(const std::string& name) const noexcept {
    for (std::size_t i = 0; i < families_.size(); ++i) {
        if (families_[i].name == name) {
            return static_cast<int>(i);
        }
    }
    if (name == "monospace") {
        for (std::size_t i = 0; i < families_.size(); ++i) {
            if (families_[i].fixed_pitch) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

std::size_t WeightedShaper::family_of(FontFamilyId id) const noexcept {
    if (id.value == 0) {
        return 0;
    }
    std::uint16_t& memo = memo_[id.value];
    if (memo == 0) {
        std::size_t family = 0;
        for (const std::string& name : resolve_font_families(id)) {
            if (const int found = find_family(name); found >= 0) {
                family = static_cast<std::size_t>(found);
                break;
            }
        }
        memo = static_cast<std::uint16_t>(family + 1);
    }
    return memo - 1U;
}

std::uint16_t WeightedShaper::face_of(std::size_t family, int weight) const noexcept {
    if (family >= families_.size()) {
        return 0;
    }
    const Family& chosen = families_[family];
    return chosen.faces[match_font_weight(chosen.weights, weight)];
}

std::size_t WeightedShaper::index_for(const TextStyle& style) const noexcept {
    return face_of(family_of(style.font_family), style.font_weight);
}

std::size_t WeightedShaper::index_for(int weight) const noexcept {
    return face_of(0, weight);
}

const WeightedShaper::Chain& WeightedShaper::chain_for(FontFamilyId id, int weight) const {
    const auto [at, added] = chains_.try_emplace({id.value, weight});
    Chain& chain = at->second;
    if (!added) {
        return chain;
    }
    const auto append = [this, &chain, weight](std::size_t family) {
        const std::uint16_t face = face_of(family, weight);
        if (std::find(chain.faces.begin(), chain.faces.end(), face) == chain.faces.end()) {
            chain.faces.push_back(face);
        }
    };
    for (const std::string& name : resolve_font_families(id)) {
        if (const int found = find_family(name); found >= 0) {
            append(static_cast<std::size_t>(found));
        }
    }
    append(0);
    if (chain.faces.size() > 1) {
        std::vector<FontFace> stack;
        stack.reserve(chain.faces.size());
        for (const std::uint16_t face : chain.faces) {
            stack.push_back(faces_[face]);
        }
        chain.shaper = std::make_unique<FallbackShaper>(std::move(stack));
    }
    return chain;
}

ShapedRun WeightedShaper::shape(std::string_view utf8, const TextStyle& style) const {
    if (shapers_.empty()) {
        return {};
    }
    const std::size_t index = index_for(style);
    ShapedRun run = shapers_[index]->shape(utf8, style);
    if (run.missing_glyphs != 0 && style.font_family.value != 0) {
        if (const Chain& chain = chain_for(style.font_family, style.font_weight);
            chain.shaper != nullptr) {
            ShapedRun mixed = chain.shaper->shape(utf8, style);
            for (Glyph& glyph : mixed.glyphs) {
                glyph.face = chain.faces[glyph.face];
            }
            return mixed;
        }
    }
    if (index != 0) {
        for (Glyph& glyph : run.glyphs) {
            glyph.face = static_cast<std::uint16_t>(index);
        }
    }
    return run;
}

ShapedRun WeightedShaper::shape_with_ranges(std::string_view utf8, const TextStyle& style,
                                            std::span<const FontFeatureRange> ranges) const {
    if (shapers_.empty()) {
        return {};
    }
    const std::size_t index = index_for(style);
    ShapedRun run = shapers_[index]->shape_with_ranges(utf8, style, ranges);
    if (index != 0) {
        for (Glyph& glyph : run.glyphs) {
            glyph.face = static_cast<std::uint16_t>(index);
        }
    }
    return run;
}

} // namespace tessera::ui::text
