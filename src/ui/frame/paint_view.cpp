// SPDX-License-Identifier: MIT

#include "tessera/ui/frame_interpolation.hpp"

#include <charconv>
#include <string>

namespace tessera::ui::frame {
namespace {

// 9 significant digits round-trip a float, so a value that was parsed from a declaration reaches
// the paint pass (which re-parses it) without a visible step. to_chars is locale-independent and
// deterministic, unlike printf, so a process locale change cannot turn a decimal point into a comma
// (which the CSS number parser would reject) between frames.
std::string format_scalar(float value) {
    char buffer[32] = {};
    const std::to_chars_result result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec != std::errc{}) {
        return "0";
    }
    return std::string(buffer, result.ptr);
}

constexpr const char* kBorderColorProperties[4] = {"border-top-color", "border-right-color",
                                                   "border-bottom-color", "border-left-color"};

} // namespace

std::optional<rendering::rhi::Mat3> InterpolationPaintView::local_transform(NodeId node) const {
    if (view_ == nullptr) {
        return std::nullopt;
    }
    const auto found = view_->find(node);
    if (found == view_->end()) {
        return std::nullopt;
    }
    return found->second.transform;
}

void InterpolationPaintView::overlay_style(NodeId node, style::ComputedStyle& style) const {
    if (view_ == nullptr) {
        return;
    }
    const auto found = view_->find(node);
    if (found == view_->end()) {
        return;
    }
    const PaintSample& sample = found->second;
    if (sample.opacity) {
        style.set("opacity", format_scalar(*sample.opacity));
    }
    if (sample.color) {
        style.set("color", style::format_color(*sample.color));
    }
    if (sample.background_color) {
        style.set("background-color", style::format_color(*sample.background_color));
    }
    for (std::size_t index = 0; index < sample.border_colors.size(); ++index) {
        if (sample.border_colors[index]) {
            style.set(kBorderColorProperties[index],
                      style::format_color(*sample.border_colors[index]));
        }
    }
    if (sample.box_shadow) {
        // `set` drops the style's derived values (the paint parse and the shadow list), so paint
        // re-parses this value instead of serving the authoritative style's cached shadow: a
        // `none` sample clears a static shadow the same way.
        style.set("box-shadow", *sample.box_shadow);
    }
    // The extended verbatim properties (issue #1738) ride the same `set`: it invalidates the paint
    // parse, so paint re-reads the sampled text (and the derived has_* flags) instead of the
    // authoritative style's cached verdicts.
    if (sample.text_shadow) {
        style.set("text-shadow", *sample.text_shadow);
    }
    if (sample.clip_path) {
        style.set("clip-path", *sample.clip_path);
    }
    if (sample.background_image) {
        style.set("background-image", *sample.background_image);
    }
    if (sample.background_size) {
        style.set("background-size", *sample.background_size);
    }
    if (sample.background_position) {
        style.set("background-position", *sample.background_position);
    }
    if (sample.background_repeat) {
        style.set("background-repeat", *sample.background_repeat);
    }
    if (sample.filter) {
        style.set("filter", *sample.filter);
    }
    if (sample.backdrop_filter) {
        style.set("backdrop-filter", *sample.backdrop_filter);
    }
    if (sample.mask_image) {
        style.set("mask-image", *sample.mask_image);
    }
}

} // namespace tessera::ui::frame
