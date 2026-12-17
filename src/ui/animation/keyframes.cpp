// SPDX-License-Identifier: MIT

#include "clip_path_interpolation.hpp"
#include "gradient_interpolation.hpp"
#include "layer_geometry_interpolation.hpp"
#include "shadow_interpolation.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/property_registration.hpp"
#include "transform_interpolation.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::animation {

namespace {

struct NumericValue {
    double value = 0.0;
    std::string unit;
    bool ok = false;
};

NumericValue parse_numeric(std::string_view value) {
    // strtod needs a terminated string; a stack copy keeps this off the heap for the usual short
    // values (a heap string per sampled property per tick was an allocation each frame, #701).
    value = tessera::detail::trim(value);
    char token[64];
    if (value.empty() || value.size() >= sizeof(token)) {
        return {};
    }
    std::copy(value.begin(), value.end(), token);
    token[value.size()] = '\0';
    char* end = nullptr;
    const double number = std::strtod(token, &end);
    if (end == nullptr || end == token || !std::isfinite(number)) {
        return {};
    }

    const std::string_view unit = tessera::detail::trim(std::string_view(end));
    for (const char c : unit) {
        if (std::isalpha(static_cast<unsigned char>(c)) == 0 && c != '%') {
            return {};
        }
    }
    return NumericValue{number, std::string(unit), true};
}

void format_number_into(std::string& out, double value) {
    if (std::abs(value) < 0.00005) {
        value = 0.0;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
    std::size_t length = std::strlen(buffer);
    while (length > 0 && buffer[length - 1] == '0') {
        --length;
    }
    if (length > 0 && buffer[length - 1] == '.') {
        --length;
    }
    out.assign(buffer, length == 0 ? std::size_t{1} : length);
    if (length == 0) {
        out[0] = '0';
    }
}

// Whether `value` can be a colour: a function other than the colour ones (a `translateX(...)`) is
// not, and rejecting it here skips a parse that lowercases and copies the text twice per sampled
// property per tick (#701).
bool may_be_color(std::string_view value) {
    value = tessera::detail::trim(value);
    const std::size_t open = value.find('(');
    if (open == std::string_view::npos) {
        return true;
    }
    const std::string_view name = tessera::detail::trim(value.substr(0, open));
    constexpr std::string_view kColorFunctions[] = {"rgb",  "rgba",       "hsl",
                                                    "hsla", "light-dark", "color-mix"};
    for (const std::string_view candidate : kColorFunctions) {
        if (name.size() != candidate.size()) {
            continue;
        }
        bool same = true;
        for (std::size_t i = 0; i < name.size() && same; ++i) {
            same = std::tolower(static_cast<unsigned char>(name[i])) == candidate[i];
        }
        if (same) {
            return true;
        }
    }
    return false;
}

// The effective registration of a keyframe property, or null. The sheet's vector is small and a
// later registration wins, so the scan runs from the end (the same rule as the computed-value
// pass).
const style::PropertyRegistration*
find_registration(const std::vector<style::PropertyRegistration>* registrations,
                  std::string_view property) {
    if (registrations == nullptr) {
        return nullptr;
    }
    for (auto it = registrations->rbegin(); it != registrations->rend(); ++it) {
        if (it->name == property) {
            return &*it;
        }
    }
    return nullptr;
}

// Writes the interpolated value into `out` in place (its buffer is reused, so a retained sample
// slot pays no allocation), returning a reference to it. The special interpolators would each
// build their own string; the `_into` forms in their headers write here instead.
std::string& interpolate_value_into(std::string& out, std::string_view property,
                                    std::string_view from, std::string_view to, double t,
                                    const style::PropertyRegistration* registration) {
    // A non-universal `@property` registration owns the interpolation: a typed pair blends by
    // type, and a mismatched pair (a different union component, or a value the syntax rejects) is
    // discrete. The untyped heuristics below would otherwise guess from the text alone.
    if (registration != nullptr && !registration->universal) {
        if (style::interpolate_registered_value_into(out, *registration, from, to, t)) {
            return out;
        }
        out.assign(t < 0.5 ? from : to);
        return out;
    }
    if (property == "visibility" && t > 0.0 && t < 1.0 &&
        (tessera::detail::trim(from) == "visible" || tessera::detail::trim(to) == "visible")) {
        // CSS Transitions 2: a visibility interpolation stays visible for the whole run when
        // either end is visible, so a fade-out is seen before the element hides.
        out.assign("visible");
        return out;
    }
    if (property == "box-shadow") {
        if (interpolate_box_shadow_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "text-shadow") {
        if (interpolate_text_shadow_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "clip-path") {
        if (interpolate_clip_path_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "transform") {
        if (interpolate_transform_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "background-image") {
        if (interpolate_gradient_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "background-size" || property == "background-position") {
        if (interpolate_layer_length_list_into(out, from, to, t)) {
            return out;
        }
    }
    if (may_be_color(from) && may_be_color(to)) {
        const style::ColorParseResult from_color = style::parse_color(from);
        const style::ColorParseResult to_color = style::parse_color(to);
        if (from_color.ok && to_color.ok) {
            style::format_color_into(out, style::interpolate_color(from_color.color, to_color.color,
                                                                   static_cast<float>(t)));
            return out;
        }
    }

    const NumericValue lhs = parse_numeric(from);
    const NumericValue rhs = parse_numeric(to);
    if (lhs.ok && rhs.ok && lhs.unit == rhs.unit) {
        format_number_into(out, lhs.value + (rhs.value - lhs.value) * t);
        out += lhs.unit;
        return out;
    }
    out.assign(t < 0.5 ? from : to);
    return out;
}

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

void sample_at_into(std::vector<style::Declaration>& result, const style::KeyframeBlock& keyframes,
                    double progress,
                    const std::vector<style::PropertyRegistration>* registrations) {
    if (keyframes.steps.empty()) {
        result.resize(0);
        return;
    }

    const double clamped = std::clamp(progress, 0.0, 1.0) * 100.0;
    std::size_t upper = 0;
    while (upper < keyframes.steps.size() && keyframes.steps[upper].offset < clamped) {
        ++upper;
    }

    if (upper == 0) {
        result = keyframes.steps.front().declarations;
        return;
    }
    if (upper >= keyframes.steps.size()) {
        result = keyframes.steps.back().declarations;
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
        if (const style::Declaration* target = last_of(to.declarations, declaration.property)) {
            interpolate_value_into(sampled.value, declaration.property, declaration.value,
                                   target->value, t,
                                   find_registration(registrations, declaration.property));
        }
    }
    for (const style::Declaration& declaration : to.declarations) {
        if (last_of(to.declarations, declaration.property) == &declaration &&
            last_of(from.declarations, declaration.property) == nullptr) {
            result[written++] = declaration;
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
}

} // namespace

void sample_keyframes_into(std::vector<style::Declaration>& out,
                           const style::KeyframeBlock& keyframes, const KeyframeTiming& timing,
                           double elapsed_seconds,
                           const std::vector<style::PropertyRegistration>* registrations) {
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
        sample_at_into(out, keyframes, eased_progress(timing, 0.0, 0.0), registrations);
        return;
    }

    const double active = elapsed_seconds - timing.delay;
    if (timing.duration <= 0.0) {
        if (fill_forwards) {
            sample_at_into(out, keyframes, eased_progress(timing, 1.0, 0.0), registrations);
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
        sample_at_into(out, keyframes, eased_progress(timing, local, iteration), registrations);
        return;
    }

    const double iteration_position = active / timing.duration;
    const double iteration = std::floor(iteration_position);
    const double local = iteration_position - iteration;
    sample_at_into(out, keyframes, eased_progress(timing, local, iteration), registrations);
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
