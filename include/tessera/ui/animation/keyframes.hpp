// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/foundation/value/value_fwd.hpp"
#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/style/syntax/keyframes.hpp"
#include "tessera/ui/style/var/property_registration.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace tessera::ui::animation {

enum class Direction : std::uint8_t {
    Normal,
    Reverse,
    Alternate,
    AlternateReverse,
};

enum class FillMode : std::uint8_t {
    None,
    Forwards,
    Backwards,
    Both,
};

// `animation-composition`: how an animation's value combines with the underlying value.
enum class Composition : std::uint8_t {
    Replace,
    Add,
    Accumulate,
};

struct KeyframeTiming {
    double duration = 1.0;
    double delay = 0.0;
    double iterations = 1.0;
    Direction direction = Direction::Normal;
    FillMode fill = FillMode::None;
    Easing easing;
    Composition composition = Composition::Replace;
};

// `registrations` (optional) are the sheet's `@property` rules. A non-universal registration makes
// an animated custom property interpolate by its registered type and canonical form; a pair that
// does not share a type flips at 50% (discrete), per CSS. Universal (`*`) registrations and every
// non-custom property keep the untyped path exactly.
std::vector<style::Declaration>
sample_keyframes(const style::KeyframeBlock& keyframes, const KeyframeTiming& timing,
                 double elapsed_seconds,
                 const std::vector<style::PropertyRegistration>* registrations = nullptr);

// The retained form of `sample_keyframes`: the same declarations written into `out`, whose
// element buffers (the vector's block and every declaration's strings) are reused in place, so a
// caller that keeps `out` across samples pays no allocation once it has grown. `out` is cleared
// first; its capacity is kept.
void sample_keyframes_into(std::vector<style::Declaration>& out,
                           const style::KeyframeBlock& keyframes, const KeyframeTiming& timing,
                           double elapsed_seconds,
                           const std::vector<style::PropertyRegistration>* registrations = nullptr,
                           std::optional<style::TransformValue>* out_transform = nullptr,
                           std::shared_ptr<const style::SampledPaintValues>* out_paint = nullptr,
                           std::shared_ptr<const style::SampledRawPaintValues>* out_raw = nullptr,
                           style::IndividualTransformValues* out_individual = nullptr);

} // namespace tessera::ui::animation
