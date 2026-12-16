// SPDX-License-Identifier: MIT
//
// ADR-143 slice 2: the context cache key (equality, normalization) and the per-node cache (the
// layout-answers-measure rule, the inline and overflow slots, clearing).

#include "layout_context_fakes.hpp"

namespace {

using namespace tessera::ui::layout::ctx;
using tessera::ui::layout::ctx::fakes::check;
using tessera::ui::layout::ctx::fakes::failures;

ContextInput input_with(AvailableSpace w, AvailableSpace h) {
    ContextInput input;
    input.avail.width = w;
    input.avail.height = h;
    return input;
}

ContextOutput output_of(float width, float height) {
    ContextOutput out;
    out.size = Size{width, height};
    out.content_size = out.size;
    return out;
}

void key_equality() {
    const ContextKey a =
        make_key(input_with(AvailableSpace::definite(100.0f), AvailableSpace::max_content()));
    const ContextKey same =
        make_key(input_with(AvailableSpace::definite(100.0f), AvailableSpace::max_content()));
    check(a == same, "equal inputs, equal keys");
    check(!(a ==
            make_key(input_with(AvailableSpace::definite(101.0f), AvailableSpace::max_content()))),
          "a different definite value is a different key");
    check(
        !(a == make_key(input_with(AvailableSpace::min_content(), AvailableSpace::max_content()))),
        "definite and min-content differ");
    check(!(make_key(input_with(AvailableSpace::min_content(), AvailableSpace::max_content())) ==
            make_key(input_with(AvailableSpace::max_content(), AvailableSpace::max_content()))),
          "min-content and max-content differ");
    check(!(a ==
            make_key(input_with(AvailableSpace::definite(100.0f), AvailableSpace::min_content()))),
          "the height axis is part of the key");
}

void key_normalization() {
    // A known dimension makes the available space of that axis irrelevant.
    ContextInput first =
        input_with(AvailableSpace::definite(300.0f), AvailableSpace::max_content());
    first.known.width = 80.0f;
    ContextInput second = input_with(AvailableSpace::min_content(), AvailableSpace::max_content());
    second.known.width = 80.0f;
    check(make_key(first) == make_key(second), "available space is ignored on a known axis");
    // ... but the known value itself is not.
    second.known.width = 81.0f;
    check(!(make_key(first) == make_key(second)), "a different known value differs");
    // A known zero is not an unknown axis.
    ContextInput zero = input_with(AvailableSpace::max_content(), AvailableSpace::max_content());
    zero.known.width = 0.0f;
    check(!(make_key(zero) ==
            make_key(input_with(AvailableSpace::max_content(), AvailableSpace::max_content()))),
          "known zero differs from unknown");
    // The value of a non-definite available space is not part of the key.
    AvailableSpace noisy = AvailableSpace::min_content();
    noisy.value = 42.0f;
    check(make_key(input_with(noisy, AvailableSpace::max_content())) ==
              make_key(input_with(AvailableSpace::min_content(), AvailableSpace::max_content())),
          "a non-definite space ignores its value");
    // The run mode and the parent size are not part of the key.
    ContextInput perform_mode =
        input_with(AvailableSpace::definite(5.0f), AvailableSpace::definite(5.0f));
    perform_mode.mode = RunMode::PerformLayout;
    perform_mode.parent_size.width = 7.0f;
    check(make_key(perform_mode) ==
              make_key(input_with(AvailableSpace::definite(5.0f), AvailableSpace::definite(5.0f))),
          "mode and parent size are not in the key");
}

void layout_answers_measure() {
    NodeLayoutCache cache;
    const ContextKey key =
        make_key(input_with(AvailableSpace::definite(10.0f), AvailableSpace::max_content()));
    check(cache.empty(), "starts empty");
    cache.store(key, RunMode::PerformLayout, output_of(10.0f, 20.0f));
    const ContextOutput* measure = cache.lookup(key, RunMode::ComputeSize);
    check(measure != nullptr && measure->size == Size{10.0f, 20.0f}, "a layout answers a measure");
    check(cache.lookup(key, RunMode::PerformLayout) != nullptr, "and answers the layout");
    check(cache.measure_count() == 0, "a layout takes no measure slot");

    NodeLayoutCache measured_only;
    measured_only.store(key, RunMode::ComputeSize, output_of(1.0f, 2.0f));
    check(measured_only.lookup(key, RunMode::ComputeSize) != nullptr,
          "a measure answers a measure");
    check(measured_only.lookup(key, RunMode::PerformLayout) == nullptr,
          "a measure never answers a layout");
    check(!measured_only.has_final(), "no final entry");

    const ContextKey other =
        make_key(input_with(AvailableSpace::definite(11.0f), AvailableSpace::max_content()));
    check(cache.lookup(other, RunMode::ComputeSize) == nullptr, "another key misses");
    cache.store(other, RunMode::PerformLayout, output_of(11.0f, 1.0f));
    check(cache.lookup(key, RunMode::PerformLayout) == nullptr,
          "a new layout replaces the final entry");
}

ContextKey definite_key(float width) {
    return make_key(input_with(AvailableSpace::definite(width), AvailableSpace::max_content()));
}

void slots_and_overflow() {
    NodeLayoutCache cache;
    cache.store(definite_key(1.0f), RunMode::ComputeSize, output_of(1.0f, 0.0f));
    cache.store(definite_key(2.0f), RunMode::ComputeSize, output_of(2.0f, 0.0f));
    check(!cache.has_overflow(), "two keys stay inline: a leaf never allocates the overflow block");
    // The same key overwrites in place.
    cache.store(definite_key(2.0f), RunMode::ComputeSize, output_of(22.0f, 0.0f));
    check(cache.measure_count() == 2 && !cache.has_overflow(), "an existing key is overwritten");
    check(cache.lookup(definite_key(2.0f), RunMode::ComputeSize)->size.width == 22.0f,
          "new value read back");

    cache.store(definite_key(3.0f), RunMode::ComputeSize, output_of(3.0f, 0.0f));
    check(cache.has_overflow() && cache.measure_count() == 3,
          "the third key allocates the overflow block");
    for (float w = 4.0f; w <= 6.0f; w += 1.0f) {
        cache.store(definite_key(w), RunMode::ComputeSize, output_of(w, 0.0f));
    }
    check(cache.measure_count() == NodeLayoutCache::kMeasureSlots, "six measure slots in all");
    for (float w = 1.0f; w <= 6.0f; w += 1.0f) {
        check(cache.lookup(definite_key(w), RunMode::ComputeSize) != nullptr,
              "all six keys present");
    }
    // The seventh replaces the oldest, then the next replaces the one after it.
    cache.store(definite_key(7.0f), RunMode::ComputeSize, output_of(7.0f, 0.0f));
    check(cache.lookup(definite_key(7.0f), RunMode::ComputeSize) != nullptr, "seventh stored");
    check(cache.measure_count() == NodeLayoutCache::kMeasureSlots, "still six slots");
    check(cache.lookup(definite_key(1.0f), RunMode::ComputeSize) == nullptr,
          "the oldest key was evicted");
    check(cache.lookup(definite_key(2.0f), RunMode::ComputeSize) != nullptr,
          "the next oldest is still there");
    cache.store(definite_key(8.0f), RunMode::ComputeSize, output_of(8.0f, 0.0f));
    check(cache.lookup(definite_key(2.0f), RunMode::ComputeSize) == nullptr,
          "then the next one goes");
}

void clearing() {
    NodeLayoutCache cache;
    for (float w = 1.0f; w <= 4.0f; w += 1.0f) {
        cache.store(definite_key(w), RunMode::ComputeSize, output_of(w, 0.0f));
    }
    cache.store(definite_key(9.0f), RunMode::PerformLayout, output_of(9.0f, 0.0f));
    check(!cache.empty(), "filled");
    cache.clear();
    check(cache.empty(), "clear forgets every entry");
    check(cache.has_overflow(), "clear keeps the overflow block for reuse");
    check(cache.lookup(definite_key(9.0f), RunMode::ComputeSize) == nullptr,
          "nothing answers after clear");
    cache.store(definite_key(1.0f), RunMode::ComputeSize, output_of(1.0f, 0.0f));
    check(cache.measure_count() == 1, "reusable after clear");
    cache.shrink();
    check(!cache.has_overflow() && cache.empty(), "shrink frees the overflow block");

    NodeLayoutCache moved_from;
    moved_from.store(definite_key(1.0f), RunMode::PerformLayout, output_of(1.0f, 1.0f));
    NodeLayoutCache moved(std::move(moved_from));
    check(moved.lookup(definite_key(1.0f), RunMode::PerformLayout) != nullptr,
          "moves with its entries");
}

} // namespace

int main() {
    key_equality();
    key_normalization();
    layout_answers_measure();
    slots_and_overflow();
    clearing();
    if (failures() == 0) {
        tessera::testing::out() << "layout_context_cache: ok\n";
    }
    return failures() == 0 ? 0 : 1;
}
