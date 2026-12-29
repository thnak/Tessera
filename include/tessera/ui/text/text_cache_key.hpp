// SPDX-License-Identifier: MIT
//
// What a text measurement or layout request is keyed on, shared by every cache that stores one
// (TextMeasureCache, the paint metrics source's layout and advance caches) so they cannot drift:
// a field that changes a glyph advance or a line break is in the key everywhere or nowhere. The
// paint-only fields (text-overflow, decoration, baseline shift) change neither and stay out.

#pragma once

#include "tessera/ui/text/text_measure.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string_view>

namespace tessera::ui::text {

[[nodiscard]] inline bool same_text_style(const TextStyle& a, const TextStyle& b) {
    return a.font_size == b.font_size && a.line_height == b.line_height &&
           a.letter_spacing == b.letter_spacing && a.word_spacing == b.word_spacing &&
           a.features == b.features && a.size_runs == b.size_runs &&
           a.feature_runs == b.feature_runs && a.first_line_indent == b.first_line_indent &&
           a.font_weight == b.font_weight && a.italic == b.italic &&
           a.font_family == b.font_family &&
           a.white_space == b.white_space && a.text_transform == b.text_transform &&
           a.text_indent == b.text_indent && a.flow_key() == b.flow_key();
}

[[nodiscard]] inline bool same_text_constraints(const TextConstraints& a,
                                                const TextConstraints& b) {
    return a.max_width == b.max_width && a.wrap == b.wrap;
}

namespace detail {

inline void mix_key(std::size_t& seed, std::size_t value) {
    seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
}

inline std::size_t float_key_bits(float value) {
    return static_cast<std::size_t>(std::bit_cast<std::uint32_t>(value));
}

} // namespace detail

[[nodiscard]] inline std::size_t hash_text_request(std::string_view text, const TextStyle& style,
                                                   const TextConstraints& constraints) {
    using detail::float_key_bits;
    using detail::mix_key;
    std::size_t seed = std::hash<std::string_view>{}(text);
    mix_key(seed, float_key_bits(style.font_size));
    mix_key(seed, float_key_bits(style.line_height));
    mix_key(seed, float_key_bits(style.letter_spacing));
    mix_key(seed, float_key_bits(style.word_spacing));
    mix_key(seed, style.features.value);
    mix_key(seed, style.size_runs.value);
    mix_key(seed, style.feature_runs.value);
    mix_key(seed, float_key_bits(style.first_line_indent));
    mix_key(seed, static_cast<std::size_t>(style.font_weight));
    mix_key(seed, static_cast<std::size_t>(style.font_family.value));
    mix_key(seed, static_cast<std::size_t>(style.italic));
    mix_key(seed, static_cast<std::size_t>(style.white_space));
    mix_key(seed, static_cast<std::size_t>(style.text_transform));
    mix_key(seed, float_key_bits(style.text_indent));
    mix_key(seed, static_cast<std::size_t>(style.flow_key()));
    mix_key(seed, float_key_bits(constraints.max_width));
    mix_key(seed, static_cast<std::size_t>(constraints.wrap));
    return seed;
}

} // namespace tessera::ui::text
