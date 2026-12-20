// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/ui/animation/style_overlay.hpp"

namespace tessera::ui::animation {

void apply_declarations(style::ComputedStyle& style,
                        const std::vector<style::Declaration>& declarations) {
    for (const style::Declaration& declaration : declarations) {
        if (declaration.property.empty()) {
            continue;
        }
        // A normalized declaration carries its typed form (ADR-085): write it directly so the
        // steady animation overlay never re-parses CSS text. Hand-built declarations and untyped
        // holes keep the raw fallback.
        if (declaration.typed.tag != style::ValueTag::None) {
            const style::PropertyId id = style::property_id(declaration.property);
            if (id != style::PropertyId::Count) {
                style.set_typed(id, declaration.typed);
                continue;
            }
        }
        style.set(declaration.property, declaration.value);
    }
}

void apply_animation_sample(style::ComputedStyle& style, const AnimationSample& sample) {
    apply_declarations(style, sample.declarations);
    // Raw fallback text (relative-unit/calc() holes) first; typed paint aggregates ride the
    // derived overlay, which every style mutation above drops, so attach it last.
    if (sample.raw_paint) {
        const style::SampledRawPaintValues& raw = *sample.raw_paint;
        if (raw.box_shadow) {
            style.set("box-shadow", *raw.box_shadow);
        }
        if (raw.text_shadow) {
            style.set("text-shadow", *raw.text_shadow);
        }
        if (raw.clip_path) {
            style.set("clip-path", *raw.clip_path);
        }
        if (raw.background_image) {
            style.set("background-image", *raw.background_image);
        }
        if (raw.background_size) {
            style.set("background-size", *raw.background_size);
        }
        if (raw.background_position) {
            style.set("background-position", *raw.background_position);
        }
        if (raw.background_repeat) {
            style.set("background-repeat", *raw.background_repeat);
        }
        if (raw.filter) {
            style.set("filter", *raw.filter);
        }
        if (raw.backdrop_filter) {
            style.set("backdrop-filter", *raw.backdrop_filter);
        }
        if (raw.mask_image) {
            style.set("mask-image", *raw.mask_image);
        }
        if (raw.path_data) {
            style.set("d", *raw.path_data);
        }
    }
    if (sample.paint) {
        style.apply_paint_overlay(sample.paint);
    }
}

void apply_animation_result(style::ComputedStyle& style, const AnimationTickResult& result,
                            std::uint64_t target) {
    for (const AnimationSample& sample : result.samples) {
        if (sample.target == target) {
            apply_animation_sample(style, sample);
        }
    }
}

AnimationOverlay collect_animation_declarations(const AnimationTickResult& result) {
    AnimationOverlay overlay;
    for (const AnimationSample& sample : result.samples) {
        std::vector<style::Declaration>& declarations = overlay[sample.target];
        for (const style::Declaration& declaration : sample.declarations) {
            if (!declaration.property.empty()) {
                declarations.push_back(declaration);
            }
        }
    }
    return overlay;
}

} // namespace tessera::ui::animation
