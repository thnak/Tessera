// SPDX-License-Identifier: MIT
//
// CSS `text-shadow` (issue #616): the list grammar, the paint-side reach, and the sink wrapper that
// paints each run's shadows behind its glyphs. The blur is a bounded offset-copy stack, the same
// kind of approximation `box-shadow` makes with its concentric fills; see
// docs/design/text-shadow.md for why, and for the cost bound.

#include "paint_properties.hpp"
#include "paint_text_shadow.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::paint::detail {

namespace {

// Unit offsets of the copies placed on one ring, at 45 degree steps. A table instead of
// sin/cos keeps the paint path free of trigonometry and makes the emitted geometry exactly
// reproducible across platforms (a golden compares these positions).
struct UnitOffset {
    float x;
    float y;
};
constexpr UnitOffset kRingOffsets[kTextShadowRingSamples] = {
    {1.0f, 0.0f},  {0.70710678f, 0.70710678f},   {0.0f, 1.0f},  {-0.70710678f, 0.70710678f},
    {-1.0f, 0.0f}, {-0.70710678f, -0.70710678f}, {0.0f, -1.0f}, {0.70710678f, -0.70710678f},
};

// Standard normal CDF: the Gaussian coverage of a blurred edge at signed distance `x` outward.
float normal_cdf(float x) {
    return 0.5f * std::erfc(-x / std::sqrt(2.0f));
}

// Emits one shadow as offset copies of `run`. A sharp shadow is one copy. A blurred one is a stack
// of rings: ring j sits at radius r_j and carries the alpha that lifts the cumulative composite to
// the Gaussian coverage at that radius, and a final centred copy carries the full colour so the
// glyph interior is solid. The rings are the text analogue of `box-shadow`'s concentric fills
// (paint_shadow.cpp): the same sigma = blur / 2, the same cumulative-alpha recurrence, and the same
// bounded layer count, so the two effects fade alike and neither can flood a batch.
void emit_shadow(PaintSink& sink, const TextDraw& run, const TextShadow& shadow, float opacity,
                 bool reduce_effects, PaintStats& stats) {
    const float alpha = shadow.color.a * opacity;
    if (alpha <= 0.0f) {
        return;
    }
    rhi::Color color = shadow.color;
    color.a = alpha;

    const auto emit_copy = [&](float dx, float dy, float copy_alpha) {
        if (copy_alpha <= 0.0f) {
            return;
        }
        TextDraw copy = run;
        copy.rect.x += dx;
        copy.rect.y += dy;
        if (copy.baseline.has_value()) {
            copy.baseline = *copy.baseline + dy;
        }
        copy.color = color;
        copy.color.a = copy_alpha;
        // A shadow is a blurred or offset impression of the glyphs: per-channel LCD coverage would
        // put colour fringes on it, so it always composites grayscale.
        copy.lcd = false;
        sink.draw_text(copy);
        ++stats.text_shadows;
    };

    if (shadow.blur <= 0.0f) {
        emit_copy(shadow.offset_x, shadow.offset_y, alpha);
        return;
    }

    const float sigma = shadow.blur * 0.5f;
    const int full_rings = std::clamp(static_cast<int>(std::ceil(shadow.blur * 0.5f)),
                                      kMinTextShadowRings, kMaxTextShadowRings);
    const int rings = reduce_effects ? std::min(full_rings, kReducedTextShadowRings) : full_rings;
    // Rings from the outer reach inward; the last band is the centred copy at full alpha.
    const int ring_count = std::max(rings - 1, 1);
    float previous = 0.0f;
    for (int j = 0; j < ring_count; ++j) {
        const float radius =
            shadow.blur * static_cast<float>(ring_count - j) / static_cast<float>(ring_count);
        const float target = alpha * normal_cdf(-radius / sigma);
        const float ring_alpha =
            previous >= 1.0f ? 0.0f : 1.0f - (1.0f - target) / (1.0f - previous);
        previous = target;
        if (ring_alpha <= 0.0f) {
            continue;
        }
        for (const UnitOffset& offset : kRingOffsets) {
            emit_copy(shadow.offset_x + offset.x * radius, shadow.offset_y + offset.y * radius,
                      ring_alpha);
        }
    }
    emit_copy(shadow.offset_x, shadow.offset_y, alpha);
}

} // namespace

namespace {

// The list for the style's own current colour, parsed once per shared style: the paint pass's
// per-node read and the reach in the style sync both read it, per frame. Colours that are not
// currentColor are folded in at parse time (a colour token or a missing one), exactly as the
// box-shadow derived slot does, so the cached list carries them too; only a `currentColor`
// token or a missing colour ever sees the caller's colour, and that caller passes the style's
// own - the cached case below.
const TextShadowList& own_text_shadows(const style::ComputedStyle& style) {
    return style.derived<TextShadowList>(
        style::ComputedStyle::DerivedSlot::TextShadows, [](const style::ComputedStyle& source) {
            return text_shadows_uncached(source, parsed_paint_style(source).current);
        });
}

bool same_color(const rhi::Color& a, const rhi::Color& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

} // namespace

const TextShadowList& text_shadow_list_for(const style::ComputedStyle& style,
                                           const rhi::Color& current_color,
                                           TextShadowList& storage) {
    if (same_color(current_color, parsed_paint_style(style).current)) {
        return own_text_shadows(style);
    }
    storage = text_shadows_uncached(style, current_color);
    return storage;
}

TextShadowList text_shadows(const style::ComputedStyle& style, const rhi::Color& current_color) {
    TextShadowList storage;
    return text_shadow_list_for(style, current_color, storage);
}

namespace {

TextShadowList convert_text_shadows(const style::TextShadowListValue& typed,
                                    const rhi::Color& current_color) {
    TextShadowList list;
    for (std::size_t i = 0; i < typed.count && i < kMaxTextShadows; ++i) {
        const style::TextShadowValue& value = typed.items[i];
        TextShadow shadow;
        shadow.offset_x = value.offset_x;
        shadow.offset_y = value.offset_y;
        shadow.blur = value.blur;
        shadow.color = value.current_color
                           ? current_color
                           : rhi::Color{value.color.r, value.color.g, value.color.b, value.color.a};
        list.items[list.count++] = shadow;
    }
    return list;
}

} // namespace

TextShadowList text_shadows_uncached(const style::ComputedStyle& style,
                                     const rhi::Color& current_color) {
    const style::TextShadowListValue* typed_ref = nullptr;
    if (const auto* overlay = style.paint_overlay(); overlay != nullptr && overlay->text_shadow) {
        typed_ref = &*overlay->text_shadow;
    } else if (const auto* aggregate = style.aggregate(style::PropertyId::TextShadow)) {
        typed_ref = std::get_if<style::TextShadowListValue>(aggregate);
    }
    if (typed_ref != nullptr) {
        return convert_text_shadows(*typed_ref, current_color);
    }
    if (!parsed_paint_style(style).has_text_shadow) {
        return {};
    }
    const auto value = style.keyword_or_raw(style::PropertyId::TextShadow);
    if (value == nullptr) {
        return {};
    }
    const auto parsed = style::aggregate_value_from_text(style::AggregateKind::TextShadows, *value);
    if (!parsed) {
        return {};
    }
    const auto* typed = std::get_if<style::TextShadowListValue>(&*parsed);
    return typed != nullptr ? convert_text_shadows(*typed, current_color) : TextShadowList{};
}

TextShadowOutsets text_shadow_outsets(const style::ComputedStyle& style) {
    TextShadowOutsets outsets;
    // Reach does not depend on the colour, so the style's own cached list serves.
    const TextShadowList& list = own_text_shadows(style);
    for (std::size_t i = 0; i < list.count; ++i) {
        const TextShadow& shadow = list.items[i];
        outsets.blurred = outsets.blurred || shadow.blur > 0.0f;
        outsets.left = std::max(outsets.left, shadow.blur - shadow.offset_x);
        outsets.right = std::max(outsets.right, shadow.blur + shadow.offset_x);
        outsets.top = std::max(outsets.top, shadow.blur - shadow.offset_y);
        outsets.bottom = std::max(outsets.bottom, shadow.blur + shadow.offset_y);
    }
    return outsets;
}

void TextShadowSink::draw_text(const TextDraw& run) {
    // Consecutive runs are one visual text block (the lines of a wrapped paragraph, the slices of a
    // span-attributed line), so their shadows are held until the block ends and then emitted
    // together. That is what keeps every shadow behind every glyph of the block: emitting each
    // run's shadow immediately would let the next run's shadow darken the previous run's glyphs.
    pending_.push_back(run);
}

void TextShadowSink::flush() {
    if (pending_.empty()) {
        return;
    }
    // CSS paints the first shadow on top, so emit the list back to front.
    for (std::size_t index = shadows_.count; index-- > 0;) {
        const TextShadow& shadow = shadows_.items[index];
        for (const TextDraw& run : pending_) {
            if (!run.text.empty()) {
                emit_shadow(*target_, run, shadow, opacity_, reduce_effects_, *stats_);
            }
        }
    }
    for (const TextDraw& run : pending_) {
        target_->draw_text(run);
    }
    pending_.clear();
}

} // namespace tessera::ui::paint::detail
