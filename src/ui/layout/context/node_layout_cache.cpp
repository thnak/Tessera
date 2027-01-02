// SPDX-License-Identifier: MIT

#include "context/node_layout_cache.hpp"

#include <cmath>
#include <memory>
#include <optional>

namespace tessera::ui::layout::ctx {

namespace {

// the old engine's `inexactEquals` (numeric/Comparison.h): measurements are floats from different
// operation orders, so the cache treats values within 0.0001 as equal.
bool inexact_equals(float a, float b) noexcept {
    return std::abs(a - b) < 0.0001f;
}

enum class MeasureMode : std::uint8_t { StretchFit, FitContent, MaxContent };

// One axis of a measurement as the old engine's cache compares it: the mode, the raw available
// space the call carried (margins included), and the border-box available size (margins removed).
struct AxisSpec {
    MeasureMode mode = MeasureMode::MaxContent;
    float raw = 0.0f;
    float border = 0.0f;
};

AxisSpec axis_from_key(const ContextKey& key, bool width, float margin) noexcept {
    AxisSpec spec;
    if (width ? key.has_known_width : key.has_known_height) {
        spec.mode = MeasureMode::StretchFit;
        spec.border = width ? key.known_width : key.known_height;
        spec.raw = spec.border + margin;
        return spec;
    }
    const AvailableSpace::Kind kind = width ? key.width_kind : key.height_kind;
    if (kind == AvailableSpace::Kind::Definite) {
        spec.mode = MeasureMode::FitContent;
        spec.raw = width ? key.avail_width : key.avail_height;
        spec.border = spec.raw - margin;
        return spec;
    }
    return spec;
}

AxisSpec axis_from_input(const ContextInput& input, bool width, float margin) noexcept {
    AxisSpec spec;
    const std::optional<float>& known = width ? input.known.width : input.known.height;
    if (known.has_value()) {
        spec.mode = MeasureMode::StretchFit;
        spec.border = *known;
        spec.raw = spec.border + margin;
        return spec;
    }
    const AvailableSpace& available = width ? input.avail.width : input.avail.height;
    if (available.kind == AvailableSpace::Kind::Definite) {
        spec.mode = MeasureMode::FitContent;
        spec.raw = available.value;
        spec.border = spec.raw - margin;
        return spec;
    }
    return spec;
}

// The four the old engine predicates of `canUseCachedMeasurement`, one axis. `last_size` is the
// measured border-box dimension the cached result held for that axis.
bool axis_is_compatible(const AxisSpec& current, const AxisSpec& last, float last_size) noexcept {
    if (current.mode == last.mode && inexact_equals(current.raw, last.raw)) {
        return true; // hasSameWidthSpec / hasSameHeightSpec
    }
    if (current.mode == MeasureMode::StretchFit && inexact_equals(current.border, last_size)) {
        return true; // sizeIsExactAndMatchesOldMeasuredSize
    }
    if (current.mode == MeasureMode::FitContent && last.mode == MeasureMode::MaxContent &&
        (current.border >= last_size || inexact_equals(current.border, last_size))) {
        return true; // oldSizeIsMaxContentAndStillFits
    }
    // newSizeIsStricterAndStillValid
    return last.mode == MeasureMode::FitContent && current.mode == MeasureMode::FitContent &&
           last.border > current.border &&
           (last_size <= current.border || inexact_equals(current.border, last_size));
}

} // namespace

NodeLayoutCache::Slot* NodeLayoutCache::measure_slot(std::size_t index) noexcept {
    if (index < kInlineMeasureSlots) {
        return &inline_[index];
    }
    return overflow_ ? &(*overflow_)[index - kInlineMeasureSlots] : nullptr;
}

const NodeLayoutCache::Slot* NodeLayoutCache::measure_slot(std::size_t index) const noexcept {
    if (index < kInlineMeasureSlots) {
        return &inline_[index];
    }
    return overflow_ ? &(*overflow_)[index - kInlineMeasureSlots] : nullptr;
}

const ContextOutput* NodeLayoutCache::lookup(const ContextKey& key, RunMode mode) const noexcept {
    if (final_.used && final_.key == key) {
        return &final_.output;
    }
    if (mode == RunMode::PerformLayout) {
        return nullptr;
    }
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        const Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (slot->used && slot->key == key) {
            return &slot->output;
        }
    }
    return nullptr;
}

const ContextOutput*
NodeLayoutCache::lookup_compatible_measure(const ContextInput& input, float margin_row,
                                           float margin_column) const noexcept {
    const AxisSpec current_width = axis_from_input(input, /*width=*/true, margin_row);
    const AxisSpec current_height = axis_from_input(input, /*width=*/false, margin_column);
    const auto compatible = [&](const Slot& slot) {
        const bool slot_content_height = slot.key.has_known_height && slot.key.avail_height != 0.0f;
        return slot.used &&
               slot_content_height == (input.known.height.has_value() && input.content_height) &&
               axis_is_compatible(current_width, axis_from_key(slot.key, true, margin_row),
                                  slot.output.size.width) &&
               axis_is_compatible(current_height, axis_from_key(slot.key, false, margin_column),
                                  slot.output.size.height);
    };
    // The old engine tries the layout cache before the measure cache; a leaf's layout is its size,
    // so the same rule applies.
    if (compatible(final_)) {
        return &final_.output;
    }
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        const Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (compatible(*slot)) {
            return &slot->output;
        }
    }
    return nullptr;
}

const ContextOutput* NodeLayoutCache::lookup_measure_only(const ContextKey& key) const noexcept {
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        const Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (slot->used && slot->key == key) {
            return &slot->output;
        }
    }
    return nullptr;
}

void NodeLayoutCache::store(const ContextKey& key, RunMode mode, const ContextOutput& output) {
    if (mode == RunMode::PerformLayout) {
        final_.key = key;
        final_.output = output;
        final_.used = true;
        return;
    }
    Slot* target = nullptr;
    Slot* free_slot = nullptr;
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (slot->used && slot->key == key) {
            target = slot;
            break;
        }
        if (!slot->used && free_slot == nullptr) {
            free_slot = slot;
        }
    }
    if (target == nullptr) {
        target = free_slot;
    }
    if (target == nullptr && overflow_ == nullptr) {
        // The inline slots are full and the third distinct key arrived: the block is allocated now.
        overflow_ = std::make_unique<Overflow>();
        target = &(*overflow_)[0];
    }
    if (target == nullptr) {
        target = measure_slot(cursor_);
        cursor_ = static_cast<std::uint8_t>((cursor_ + 1U) % kMeasureSlots);
    }
    target->key = key;
    target->output = output;
    target->used = true;
}

void NodeLayoutCache::clear_measures() noexcept {
    for (Slot& slot : inline_) {
        slot.used = false;
    }
    if (overflow_) {
        for (Slot& slot : *overflow_) {
            slot.used = false;
        }
    }
    cursor_ = 0;
    min_content_width_ = -1.0f;
}

void NodeLayoutCache::clear() noexcept {
    final_.used = false;
    for (Slot& slot : inline_) {
        slot.used = false;
    }
    if (overflow_) {
        for (Slot& slot : *overflow_) {
            slot.used = false;
        }
    }
    cursor_ = 0;
    min_content_width_ = -1.0f;
}

void NodeLayoutCache::shrink() noexcept {
    clear();
    overflow_.reset();
}

std::size_t NodeLayoutCache::measure_count() const noexcept {
    std::size_t count = 0;
    for (std::size_t i = 0; i < kMeasureSlots; ++i) {
        const Slot* slot = measure_slot(i);
        if (slot == nullptr) {
            break;
        }
        if (slot->used) {
            ++count;
        }
    }
    return count;
}

} // namespace tessera::ui::layout::ctx
