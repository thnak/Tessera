// SPDX-License-Identifier: MIT

#include "animation_paint_values.hpp"
#include "clip_path_interpolation.hpp"
#include "keyframe_text.hpp"
#include "keyframes_paint.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/var/property_registration.hpp"
#include "transform_typed.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::ui::animation {

namespace {

double directed_progress(double local, double iteration, Direction direction) {
    switch (direction) {
    case Direction::Normal:
        return local;
    case Direction::Reverse:
        return 1.0 - local;
    case Direction::Alternate:
        return std::fmod(iteration, 2.0) < 1.0 ? local : 1.0 - local;
    case Direction::AlternateReverse:
        return std::fmod(iteration, 2.0) < 1.0 ? 1.0 - local : local;
    }
    return local;
}

double eased_progress(const KeyframeTiming& timing, double local, double iteration) {
    return ease(timing.easing,
                static_cast<float>(directed_progress(local, iteration, timing.direction)));
}

constexpr const char* kPaintBorderColorProperties[4] = {"border-top-color", "border-right-color",
                                                        "border-bottom-color", "border-left-color"};

struct TransformView {
    const style::TransformValue* value = nullptr;
    bool none = false;
};

// The typed transform of a declaration: a parsed TransformValue aggregate, or the `none` keyword.
// Runtime start normalizes declarations into the inline tables, so these live process-wide.
std::optional<TransformView> typed_transform_view(const style::Declaration& declaration) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag == style::ValueTag::InlineRef) {
        const style::AggregateTable::Entry& entry =
            style::inline_typed_tables().aggregates.at(typed.payload);
        if (entry.kind == style::AggregateKind::Transform) {
            if (const auto* value = std::get_if<style::TransformValue>(&entry.value)) {
                return TransformView{value, false};
            }
        }
        return std::nullopt;
    }
    if (typed.tag == style::ValueTag::InlineKeyword) {
        if (style::symbols().name(style::Symbol{typed.payload}) == "none") {
            return TransformView{nullptr, true};
        }
    }
    return std::nullopt;
}

style::TransformValue transform_or_empty(const TransformView& view) {
    if (view.none || view.value == nullptr) {
        return {};
    }
    return *view.value;
}

void assign_transform(std::optional<style::TransformValue>* out,
                      const style::Declaration& declaration) {
    if (out == nullptr) {
        return;
    }
    if (const auto view = typed_transform_view(declaration)) {
        *out = transform_or_empty(*view);
    } else {
        out->reset();
    }
}

bool typed_number(const style::Declaration& declaration, float& value) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag == style::ValueTag::Number || typed.tag == style::ValueTag::Integer) {
        value = typed.as_float();
        return true;
    }
    return false;
}

bool typed_color(const style::Declaration& declaration, style::ColorRgba& color) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag == style::ValueTag::InlineColor) {
        color = style::inline_typed_tables().colors.at(typed.payload);
        return true;
    }
    return false;
}

float css_channel(float value) {
    const float clamped = std::clamp(value, 0.0f, 1.0f);
    return static_cast<float>(std::lround(clamped * 255.0f)) / 255.0f;
}

// The colour a CSS text round trip yields: 8-bit channels and alpha rounded to three decimals by
// `format_color` (ADR-085: typed interpolation feeds paint samples the rounded values the parsed
// text used to).
style::ColorRgba css_round_color(const style::ColorRgba& color) {
    style::ColorRgba out;
    out.r = css_channel(color.r);
    out.g = css_channel(color.g);
    out.b = css_channel(color.b);
    const float alpha = std::clamp(color.a, 0.0f, 1.0f);
    if (std::abs(alpha - 1.0f) < 0.0005f) {
        out.a = 1.0f;
    } else {
        char buffer[32] = {};
        std::snprintf(buffer, sizeof(buffer), "%.3f", alpha);
        out.a = std::strtof(buffer, nullptr);
    }
    return out;
}

float round_text_number(double value) {
    if (std::abs(value) < 0.00005) {
        return 0.0f;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    return std::strtof(buffer, nullptr);
}

bool is_paint_color_property(std::string_view property) {
    // `fill`/`stroke` are SVG paint colours (issue #1322): a keyframe pair blends them with the
    // same colour interpolation as any other paint colour, including the authored colour space.
    if (property == "color" || property == "background-color" || property == "fill" ||
        property == "stroke") {
        return true;
    }
    for (const char* border : kPaintBorderColorProperties) {
        if (property == border) {
            return true;
        }
    }
    return false;
}

void assign_transform_from_declarations(std::optional<style::TransformValue>* out,
                                        const std::vector<style::Declaration>& declarations) {
    if (out == nullptr) {
        return;
    }
    out->reset();
    for (const style::Declaration& declaration : declarations) {
        if (declaration.property == "transform") {
            assign_transform(out, declaration);
        }
    }
}

void sample_at_into(std::vector<style::Declaration>& result, const style::KeyframeBlock& keyframes,
                    double progress, const std::vector<style::PropertyRegistration>* registrations,
                    std::optional<style::TransformValue>* out_transform,
                    std::shared_ptr<const style::SampledPaintValues>* out_paint,
                    std::shared_ptr<const style::SampledRawPaintValues>* out_raw) {
    if (out_transform != nullptr) {
        out_transform->reset();
    }
    keyframes_paint::PaintState paint_state;
    if (keyframes.steps.empty()) {
        result.resize(0);
        keyframes_paint::publish_paint(std::move(paint_state), out_paint, out_raw);
        return;
    }

    const double clamped = std::clamp(progress, 0.0, 1.0) * 100.0;
    std::size_t upper = 0;
    while (upper < keyframes.steps.size() && keyframes.steps[upper].offset < clamped) {
        ++upper;
    }

    if (upper == 0) {
        result = keyframes.steps.front().declarations;
        assign_transform_from_declarations(out_transform, result);
        keyframes_paint::populate_all_paint(paint_state, result);
        keyframes_paint::publish_paint(std::move(paint_state), out_paint, out_raw);
        return;
    }
    if (upper >= keyframes.steps.size()) {
        result = keyframes.steps.back().declarations;
        assign_transform_from_declarations(out_transform, result);
        keyframes_paint::populate_all_paint(paint_state, result);
        keyframes_paint::publish_paint(std::move(paint_state), out_paint, out_raw);
        return;
    }

    const style::KeyframeStep& from = keyframes.steps[upper - 1];
    const style::KeyframeStep& to = keyframes.steps[upper];
    const double span = to.offset - from.offset;
    const double t = span <= 0.0 ? 0.0 : (clamped - from.offset) / span;

    // Linear scans over the (tiny) steps instead of two std::maps: the maps cost a node per
    // declaration per sampled frame (#701). Later duplicates win, as with the map assignment;
    // output keeps the map's property-sorted order.
    const auto last_of = [](const std::vector<style::Declaration>& list,
                            std::string_view property) -> const style::Declaration* {
        for (std::size_t i = list.size(); i-- > 0;) {
            if (list[i].property == property) {
                return &list[i];
            }
        }
        return nullptr;
    };

    // The retained buffer is reused slot by slot: each output declaration overwrites the one at
    // its index (strings assigned in place), and only a longer result than the buffer has ever
    // held grows it. The buffer is never shrunk below `written` mid-sample: `resize` down then
    // up would destroy the tail declarations' string buffers and re-allocate them next tick, so
    // the logical shrink happens once, at the end. The `from`/`to` declarations are read through
    // pointers into the keyframe block, never into `result`, so overwriting while reading is
    // safe.
    const std::size_t capacity = from.declarations.size() + to.declarations.size();
    if (result.size() < capacity) {
        result.resize(capacity);
    }
    std::size_t written = 0;
    for (const style::Declaration& declaration : from.declarations) {
        if (last_of(from.declarations, declaration.property) != &declaration) {
            continue;
        }
        style::Declaration& sampled = result[written++];
        sampled.property = declaration.property;
        sampled.value = declaration.value;
        sampled.important = declaration.important;
        sampled.offset = declaration.offset;
        sampled.typed = declaration.typed;
        const style::Declaration* target = last_of(to.declarations, declaration.property);
        if (target == nullptr) {
            if (declaration.property == "transform") {
                assign_transform(out_transform, declaration);
            }
            (void)keyframes_paint::populate_endpoint_paint(paint_state, declaration);
            continue;
        }
        const std::string& property = declaration.property;
        {
            const style::PropertyId paint_id = style::property_id(property);
            if (paint_id != style::PropertyId::Count &&
                keyframes_paint::blend_typed_paint(paint_state, paint_id, declaration, target, t,
                                                   sampled)) {
                continue;
            }
        }
        if (property == "transform") {
            const auto from_view = typed_transform_view(declaration);
            const auto to_view = typed_transform_view(*target);
            if (from_view && to_view) {
                if (const auto blended = interpolate_transform_typed(
                        transform_or_empty(*from_view), transform_or_empty(*to_view), t)) {
                    format_transform_typed_into(sampled.value, *blended);
                    if (out_transform != nullptr) {
                        *out_transform = *blended;
                    }
                    continue;
                }
                // Not interpolable (different shapes, a matrix): the text interpolator is discrete
                // too; pick the nearer endpoint without re-parsing the values.
                const bool use_from = t < 0.5;
                sampled.value = use_from ? declaration.value : target->value;
                sampled.typed = use_from ? declaration.typed : target->typed;
                if (out_transform != nullptr) {
                    assign_transform(out_transform, use_from ? declaration : *target);
                }
                continue;
            }
        }
        if (property == "opacity") {
            float from_value = 0.0f;
            float to_value = 0.0f;
            if (typed_number(declaration, from_value) && typed_number(*target, to_value)) {
                const float value =
                    round_text_number(static_cast<double>(from_value) +
                                      (static_cast<double>(to_value) - from_value) * t);
                format_keyframe_number_into(sampled.value, value);
                sampled.typed = style::ComputedValue::number(value);
                continue;
            }
        }
        float level = 0.0f;
        if (property == "z-index" &&
            interpolate_z_index_into(sampled.value, declaration.value, target->value, t, level)) {
            sampled.typed = style::ComputedValue::number(level);
            continue;
        }
        if (is_paint_color_property(property)) {
            style::ColorRgba from_color;
            style::ColorRgba to_color;
            if (typed_color(declaration, from_color) && typed_color(*target, to_color)) {
                // The typed colour is the resolved sRGB value; the authored `value` text still
                // names the space the keyframe was written in, so it selects the interpolation
                // space (CSS Color 4 section 12). A transition's synthetic declarations have no
                // authored text, which keeps them on the sRGB default.
                const auto space =
                    style::color_interpolation_space(declaration.value, target->value);
                const style::ColorRgba blended =
                    space ? style::interpolate_color_in_space(from_color, to_color,
                                                              static_cast<float>(t), *space)
                          : style::interpolate_color(from_color, to_color, static_cast<float>(t));
                style::format_color_into(sampled.value, blended);
                sampled.typed = style::inline_color_value(css_round_color(blended));
                continue;
            }
            // A `currentcolor` endpoint (or another non-colour form) cannot blend: discrete.
            if (declaration.typed.tag != style::ValueTag::None &&
                target->typed.tag != style::ValueTag::None) {
                const bool use_from = t < 0.5;
                sampled.value = use_from ? declaration.value : target->value;
                sampled.typed = use_from ? declaration.typed : target->typed;
                continue;
            }
        }
        // Typed scalar interpolation (lengths/percentages/times/angles/numbers): the sampler
        // blends the parsed records directly and writes the canonical CSS text, never re-parsing
        // the endpoint strings on steady frames. Mismatched units/tags fall through to the text
        // fallback, where the typed slot is cleared so the overlay never carries a stale endpoint.
        {
            const style::ComputedValue& lhs = declaration.typed;
            const style::ComputedValue& rhs = target->typed;
            const bool same_scalar =
                lhs.tag == rhs.tag &&
                (lhs.tag == style::ValueTag::Length ? lhs.unit == rhs.unit
                 : lhs.tag == style::ValueTag::Time ? lhs.unit == rhs.unit
                                                    : lhs.tag != style::ValueTag::None);
            if (same_scalar &&
                (lhs.tag == style::ValueTag::Length || lhs.tag == style::ValueTag::Percent ||
                 lhs.tag == style::ValueTag::Time || lhs.tag == style::ValueTag::Angle ||
                 lhs.tag == style::ValueTag::Number)) {
                const float value =
                    round_text_number(static_cast<double>(lhs.as_float()) +
                                      (static_cast<double>(rhs.as_float()) - lhs.as_float()) * t);
                style::ComputedValue blended = lhs;
                blended.payload = std::bit_cast<std::uint32_t>(value);
                format_keyframe_number_into(sampled.value, value);
                if (lhs.tag == style::ValueTag::Length) {
                    sampled.value += style::unit_suffix(lhs.unit);
                } else if (lhs.tag == style::ValueTag::Percent) {
                    sampled.value += '%';
                } else if (lhs.tag == style::ValueTag::Time) {
                    sampled.value += lhs.unit == style::Unit::Millis ? "ms" : "s";
                } else if (lhs.tag == style::ValueTag::Angle) {
                    sampled.value += "deg";
                }
                sampled.typed = blended;
                continue;
            }
        }
        interpolate_keyframe_value_into(sampled.value, property, declaration.value, target->value,
                                        t, find_keyframe_registration(registrations, property));
        sampled.typed = style::ComputedValue{};
        {
            const style::PropertyId paint_id = style::property_id(property);
            if (keyframes_paint::paint_only_property(paint_id)) {
                keyframes_paint::store_raw_paint(paint_state, paint_id, sampled.value);
            }
        }
    }
    for (const style::Declaration& declaration : to.declarations) {
        if (last_of(to.declarations, declaration.property) == &declaration &&
            last_of(from.declarations, declaration.property) == nullptr) {
            result[written++] = declaration;
            if (declaration.property == "transform") {
                assign_transform(out_transform, declaration);
            }
            (void)keyframes_paint::populate_endpoint_paint(paint_state, declaration);
        }
    }
    // Sort only the written prefix, then shrink the logical size. The tail slots at or past
    // `written` were never written this tick, so shrinking destroys only stale buffers from
    // earlier longer samples; a steady sample of the same shape reuses the written prefix's
    // buffers, which is where the per-tick string work is.
    std::sort(result.begin(), result.begin() + static_cast<std::ptrdiff_t>(written),
              [](const style::Declaration& l, const style::Declaration& r) {
                  return l.property < r.property;
              });
    result.resize(written);
    keyframes_paint::publish_paint(std::move(paint_state), out_paint, out_raw);
}

} // namespace

void sample_keyframes_into(std::vector<style::Declaration>& out,
                           const style::KeyframeBlock& keyframes, const KeyframeTiming& timing,
                           double elapsed_seconds,
                           const std::vector<style::PropertyRegistration>* registrations,
                           std::optional<style::TransformValue>* out_transform,
                           std::shared_ptr<const style::SampledPaintValues>* out_paint,
                           std::shared_ptr<const style::SampledRawPaintValues>* out_raw) {
    if (out_transform != nullptr) {
        out_transform->reset();
    }
    if (out_paint != nullptr) {
        out_paint->reset();
    }
    if (out_raw != nullptr) {
        out_raw->reset();
    }
    // No `out.clear()` here: clearing destroys the retained declarations (and their string
    // buffers), which is exactly the re-allocation this form exists to avoid. Every path below
    // sets the logical size explicitly (`sample_at_into` resizes to what it wrote; the empty
    // paths shrink to zero, which destroys only already-written-out slots).
    if (!std::isfinite(elapsed_seconds) || !std::isfinite(timing.delay) ||
        !std::isfinite(timing.duration) || timing.duration < 0.0 || std::isnan(timing.iterations) ||
        timing.iterations <= 0.0) {
        out.resize(0);
        return;
    }

    const bool fill_backwards = timing.fill == FillMode::Backwards || timing.fill == FillMode::Both;
    const bool fill_forwards = timing.fill == FillMode::Forwards || timing.fill == FillMode::Both;

    if (elapsed_seconds < timing.delay) {
        if (!fill_backwards) {
            out.resize(0);
            return;
        }
        // CSS Easing "before flag": a step function has not taken its first jump before the
        // animation starts, so `step-start` shows the first keyframe for the whole delay.
        const bool before_first_step = timing.easing.kind == EasingKind::Steps &&
                                       directed_progress(0.0, 0.0, timing.direction) == 0.0;
        sample_at_into(out, keyframes, before_first_step ? 0.0 : eased_progress(timing, 0.0, 0.0),
                       registrations, out_transform, out_paint, out_raw);
        return;
    }

    const double active = elapsed_seconds - timing.delay;
    if (timing.duration <= 0.0) {
        if (fill_forwards) {
            sample_at_into(out, keyframes, eased_progress(timing, 1.0, 0.0), registrations,
                           out_transform, out_paint, out_raw);
        } else {
            out.resize(0);
        }
        return;
    }

    const double total = timing.duration * timing.iterations;
    if (std::isfinite(total) && active >= total) {
        if (!fill_forwards) {
            out.resize(0);
            return;
        }
        const double whole = std::floor(timing.iterations);
        const bool exact = timing.iterations == whole;
        const double iteration = exact ? std::max(0.0, whole - 1.0) : whole;
        const double local = exact ? 1.0 : timing.iterations - whole;
        sample_at_into(out, keyframes, eased_progress(timing, local, iteration), registrations,
                       out_transform, out_paint, out_raw);
        return;
    }

    const double iteration_position = active / timing.duration;
    const double iteration = std::floor(iteration_position);
    const double local = iteration_position - iteration;
    sample_at_into(out, keyframes, eased_progress(timing, local, iteration), registrations,
                   out_transform, out_paint, out_raw);
}

std::vector<style::Declaration>
sample_keyframes(const style::KeyframeBlock& keyframes, const KeyframeTiming& timing,
                 double elapsed_seconds,
                 const std::vector<style::PropertyRegistration>* registrations) {
    std::vector<style::Declaration> result;
    sample_keyframes_into(result, keyframes, timing, elapsed_seconds, registrations);
    return result;
}

} // namespace tessera::ui::animation
