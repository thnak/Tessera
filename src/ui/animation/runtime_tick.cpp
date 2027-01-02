// SPDX-License-Identifier: MIT

// The tick half of the animation runtime (docs/design/animation-runtime/ section 5): the
// retained `tick_into` advance, completion delivery and sample emission, plus the per-entry
// sample cache that lets a frozen entry or a settled fill re-emit without re-running its
// interpolation. Split out of runtime.cpp, which sits at its line limit (the same split
// runtime_events.cpp took for the event half).

#include "composition_apply.hpp"
#include "runtime_scroll.hpp"
#include "tessera/ui/animation/property_dirty.hpp"
#include "tessera/ui/animation/runtime.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace tessera::ui::animation {
namespace {

bool is_finished(const AnimationEntry& entry) {
    if (!std::isfinite(entry.timing.iterations)) {
        return false;
    }
    if (entry.timing.duration <= 0.0) {
        return entry.elapsed >= entry.timing.delay;
    }
    const double total = entry.timing.delay + entry.timing.duration * entry.timing.iterations;
    return std::isfinite(total) && entry.elapsed >= total;
}

// The earlier-sample count `compose_sample` reads for an entry at its position in this tick's
// emission order. A stored sample is only reusable while that count is unchanged (see
// `AnimationEntry::cached_declarations`).
std::size_t earlier_target_samples(std::span<const AnimationSample> samples, std::uint64_t target) {
    std::size_t count = 0;
    for (const AnimationSample& sample : samples) {
        if (sample.target == target) {
            ++count;
        }
    }
    return count;
}

// `earlier` is the samples before this entry's slot (see `emit_sample`).
// Like `earlier_target_samples` but stops as soon as the count exceeds `cap` (the stored count
// a cache check compares against): a mismatch is proven without scanning the rest of the prefix.
std::size_t earlier_target_samples_capped(std::span<const AnimationSample> samples,
                                          std::uint64_t target, std::size_t cap) {
    std::size_t count = 0;
    for (const AnimationSample& sample : samples) {
        if (sample.target == target && ++count > cap) {
            return count;
        }
    }
    return count;
}

void store_cache(AnimationEntry& entry, AnimationSample& sample,
                 std::span<const AnimationSample> earlier, bool settled) {
    // Copy into the retained cache buffers rather than moving out of the emitted sample, whose
    // strings the result keeps for its consumers. Field by field with headroom: a plain
    // copy-assign sizes each cache string exactly, so the first later value one character
    // longer would re-allocate; reserving past the current length keeps a steady tick
    // allocation-free as values change length (the growth is paid once, in warm-up).
    const std::vector<style::Declaration>& source = sample.declarations;
    if (entry.cached_declarations.size() < source.size()) {
        entry.cached_declarations.resize(source.size());
    }
    for (std::size_t i = 0; i < source.size(); ++i) {
        style::Declaration& cached = entry.cached_declarations[i];
        cached.property = source[i].property;
        cached.value = source[i].value;
        cached.important = source[i].important;
        cached.offset = source[i].offset;
        cached.typed = source[i].typed;
        if (cached.value.capacity() < cached.value.size() * 2 + 8) {
            cached.value.reserve(cached.value.size() * 2 + 8);
        }
        if (cached.property.capacity() < cached.property.size() * 2 + 8) {
            cached.property.reserve(cached.property.size() * 2 + 8);
        }
    }
    entry.cached_declarations.resize(source.size());
    entry.cached_transform = sample.transform;
    entry.cached_individual = sample.individual;
    entry.cached_paint = sample.paint;
    entry.cached_raw_paint = sample.raw_paint;
    entry.cache_target_samples = entry.timing.composition == Composition::Replace
                                     ? 0
                                     : earlier_target_samples(earlier, entry.target);
    entry.cache_valid = true;
    entry.cache_settled = settled;
}

void assign_from_cache(AnimationSample& sample, const AnimationEntry& entry) {
    // The declaration strings are assigned in place (`sample_keyframes_into`'s discipline), so
    // re-emitting a held or frozen sample reuses the emitting slot's buffers instead of
    // allocating a fresh vector copy.
    const std::vector<style::Declaration>& cached = entry.cached_declarations;
    if (sample.declarations.size() < cached.size()) {
        sample.declarations.resize(cached.size());
    }
    for (std::size_t i = 0; i < cached.size(); ++i) {
        sample.declarations[i].property = cached[i].property;
        sample.declarations[i].value = cached[i].value;
        sample.declarations[i].important = cached[i].important;
        sample.declarations[i].offset = cached[i].offset;
        sample.declarations[i].typed = cached[i].typed;
    }
    sample.declarations.resize(cached.size());
    sample.transform = entry.cached_transform;
    sample.individual = entry.cached_individual;
    sample.paint = entry.cached_paint;
    sample.raw_paint = entry.cached_raw_paint;
}

// Emits `entry`'s sample into the next retained slot of `result` (growing the vector once, then
// reusing the slot and every string buffer inside it). A frozen or settled entry whose composed
// sample is unchanged re-emits from its cache instead of re-running the interpolation; every
// other entry samples fresh into the slot and re-stores its cache from the composed result.
void emit_sample(AnimationTickResult& result, std::size_t& slot_index, AnimationEntry& entry,
                 const std::vector<style::PropertyRegistration>* registrations, bool frozen,
                 bool settled) {
    // The samples vector keeps every slot it has ever grown during a tick (it is only shrunk to
    // the emitted count at the end of emission), so a steady tick overwrites the slot at
    // `slot_index` in place instead of destroying and remaking it. `earlier` is the prefix of
    // already-emitted samples composition reads.
    const std::size_t earlier = slot_index;
    AnimationSample& sample = [&]() -> AnimationSample& {
        if (earlier < result.samples.size()) {
            return result.samples[earlier];
        }
        result.samples.emplace_back();
        return result.samples.back();
    }();
    ++slot_index;
    sample.id = entry.id;
    sample.target = entry.target;
    sample.held = false;
    // A `Replace` entry's sample never reads earlier samples, so its cache is reusable
    // unconditionally; an `Add`/`Accumulate` entry's composed value depends on how many
    // same-target samples preceded it, which must still match the stored count.
    if (entry.cache_valid && (settled ? entry.cache_settled : frozen) &&
        (entry.timing.composition == Composition::Replace ||
         entry.cache_target_samples ==
             earlier_target_samples_capped(
                 std::span<const AnimationSample>(result.samples.data(), earlier), entry.target,
                 entry.cache_target_samples))) {
        assign_from_cache(sample, entry);
        return;
    }
    sample.individual = {};
    sample_keyframes_into(sample.declarations, entry.keyframes, entry.timing, entry.elapsed,
                          registrations, &sample.transform, &sample.paint, &sample.raw_paint,
                          &sample.individual);
    // Compose against the samples before this slot, which are already final this tick.
    compose_sample_span(std::span<const AnimationSample>(result.samples.data(), earlier), entry,
                        sample);
    store_cache(entry, sample, std::span<const AnimationSample>(result.samples.data(), earlier),
                settled);
}

} // namespace

void AnimationRuntime::clear_cache(AnimationEntry& entry) {
    entry.cached_declarations.clear();
    entry.cached_transform.reset();
    entry.cached_individual = {};
    entry.cached_paint.reset();
    entry.cached_raw_paint.reset();
    entry.cache_valid = false;
    entry.cache_settled = false;
    entry.cache_target_samples = 0;
}

AnimationTickResult AnimationRuntime::tick(double dt) {
    AnimationTickResult result;
    tick_into(result, dt);
    return result;
}

void AnimationRuntime::tick_into(AnimationTickResult& result, double dt) {
    // `result.samples` is deliberately not cleared: clearing would destroy every retained slot
    // (and its declaration buffers) that this tick is about to overwrite in place. Emission
    // overwrites by index over the grown vector and shrinks it to the emitted count at the end.
    result.finished.clear();
    result.dirty = Dirty::Clean;
    result.keep_awake = false;
    finished_entries_.clear();
    finished_callbacks_.clear();
    if (!std::isfinite(dt) || dt < 0.0) {
        // A scrubbed entry keeps the loop awake only while its progress is moving (see the wake
        // rule in the advance loop); with no usable step there is nothing to derive from, so a
        // bound entry wakes exactly when the timeline's current epoch differs from the one it
        // last sampled at (`scroll_progress_moved` compares the pre/post-derive stamps of the
        // last derive, which says nothing about progress that moved after it, so it cannot
        // answer here).
        result.keep_awake =
            std::any_of(entries_.begin(), entries_.end(), [this](const AnimationEntry& entry) {
                return entry.timeline != nullptr
                           ? !frozen(entry) && entry.timeline->epoch() != entry.timeline_epoch
                           : !frozen(entry) && !entry.unseen;
            });
        return;
    }

    now_ += dt;
    const std::size_t first_new_event = pending_events_.size();
    // Two phases: collect finished slots first, move them second. Moving inside the loop
    // would leave a husk to mark for compaction (use-after-move); indices avoid touching it.
    std::vector<std::size_t>& finished_slots = finished_slots_;
    finished_slots.clear();
    for (std::size_t slot = 0; slot < entries_.size(); ++slot) {
        AnimationEntry& entry = entries_[slot];
        if (entry.timeline != nullptr) {
            // Scroll-driven (issue #1721, docs/design/animation-runtime/ section 18): the
            // elapsed time derives from the timeline's progress, never from `dt`, and the entry
            // never finishes by clock — it stays active while bound so scrubbing backwards
            // re-samples earlier values instead of trapping in `fills_`. A paused entry is frozen:
            // play-state wins, so progress changes are ignored until resume, when the next tick
            // jumps straight to the current progress. Scrubbed entries emit no progress events:
            // elapsed is not monotone, so Start/Iteration/End have no meaning for them.
            if (frozen(entry)) {
                continue;
            }
            derive_scroll_elapsed(entry);
            continue;
        }
        if (frozen(entry)) {
            continue;
        }

        entry.elapsed += dt;
        report_progress(entry);
        if (!is_finished(entry)) {
            continue;
        }

        result.finished.push_back(entry.id);
        if (entry.timing.fill == FillMode::Forwards || entry.timing.fill == FillMode::Both) {
            entry.elapsed = entry.timing.delay + entry.timing.duration * entry.timing.iterations;
        }
        finished_slots.push_back(slot);
    }
    for (const std::size_t slot : finished_slots) {
        finished_entries_.push_back(std::move(entries_[slot]));
    }
    for (auto it = finished_slots.rbegin(); it != finished_slots.rend(); ++it) {
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(*it));
    }

    for (AnimationEntry& entry : finished_entries_) {
        const AnimationId id = entry.id;
        const double active = entry.timing.duration * entry.timing.iterations;
        push_event(entry, AnimationPhase::End, active,
                   entry.start_time + std::max(entry.timing.delay, 0.0) + active);
        // The retained fill keeps its own callback: a restart revives it and its next completion
        // must fire again (docs/design/animation-runtime/ section 7), so a filling entry's
        // callback is COPIED into the tick's invocation list, never moved out. A non-filling
        // entry is discarded after this tick, so its callback moves (no copy).
        const bool fills =
            entry.timing.fill == FillMode::Forwards || entry.timing.fill == FillMode::Both;
        if (entry.on_complete) {
            if (fills) {
                finished_callbacks_.push_back(FinishedCallback{id, entry.on_complete});
            } else {
                finished_callbacks_.push_back(FinishedCallback{id, std::move(entry.on_complete)});
            }
        }
        if (fills) {
            fills_.push_back(std::move(entry));
        }
    }
    finished_entries_.clear();
    // Events happened at different times inside this step (a short animation ended before a long
    // one started its second iteration): deliver them in that order, ties by start order.
    std::stable_sort(pending_events_.begin() + static_cast<std::ptrdiff_t>(first_new_event),
                     pending_events_.end(),
                     [](const AnimationEvent& lhs, const AnimationEvent& rhs) {
                         return lhs.at != rhs.at ? lhs.at < rhs.at : lhs.id < rhs.id;
                     });
    for (FinishedCallback& entry : finished_callbacks_) {
        entry.callback(entry.id);
    }
    finished_callbacks_.clear();

    // Samples are emitted in entries order, then fills order (the documented tick order). The
    // retained result's slots are overwritten in place; a frozen entry re-emits its stored
    // declarations and a settled fill does the same, so neither re-runs its interpolation.
    std::size_t emitted = 0;
    for (AnimationEntry& entry : entries_) {
        const bool was_frozen = frozen(entry);
        // A settled scrub re-emits the same sample every tick (the pipeline still needs it for
        // the style overlay), but its value cannot have changed since the tick that derived it,
        // so it is `held` exactly like a settled fill: the pipeline must not re-dirty the node
        // or keep the loop awake for an offset that did not move (issue #1721 slice 2). The
        // first tick after a move (or after start/restart, whose epoch stamp predates the
        // derive) is not held, so the moved value still repaints once.
        const bool settled_scrub =
            entry.timeline != nullptr && !was_frozen && !scroll_progress_moved(entry);
        emit_sample(result, emitted, entry, property_registrations_, was_frozen, false);
        AnimationSample& sample = result.samples[emitted - 1];
        sample.held = sample.held || settled_scrub || entry.unseen;
        if (!entry.unseen && (!was_frozen || !sample.held)) {
            result.dirty = result.dirty | dirty_for_declarations(sample.declarations);
        }
    }
    for (AnimationEntry& fill : fills_) {
        // A fill that finished this very tick must sample fresh: its elapsed was clamped to the
        // end after its last active sample was cached, so the cache holds a mid-run value.
        // `fill_reported` flips on that first settled emission, after which the value is pinned
        // and the cache is exact (a restart clears the cache, so a revived fill re-samples too).
        emit_sample(result, emitted, fill, property_registrations_, true, true);
        AnimationSample& sample = result.samples[emitted - 1];
        sample.held = fill.fill_reported;
        if (!sample.held) {
            result.dirty = result.dirty | dirty_for_declarations(sample.declarations);
            fill.fill_reported = true;
        }
    }
    result.samples.resize(emitted);

    // Wake rule (issue #1721): a scroll-driven entry keeps the loop awake only on ticks where its
    // progress actually moved — a settled offset must let the pacer idle (the P19 wake
    // discipline). Time-driven entries keep the original rule.
    result.keep_awake =
        std::any_of(entries_.begin(), entries_.end(), [this](const AnimationEntry& entry) {
            return entry.timeline != nullptr ? scroll_progress_moved(entry)
                                             : !frozen(entry) && !entry.unseen;
        });
}

bool AnimationRuntime::scroll_progress_moved(const AnimationEntry& entry) const {
    // Play-state wins: a paused (or suspend-frozen) scrub entry neither derives nor wakes, even
    // though the timeline has moved on. An unfrozen entry moved exactly when this tick's derive
    // changed its progress (see `derive_scroll_elapsed`).
    if (frozen(entry)) {
        return false;
    }
    return entry.timeline != nullptr && entry.timeline_moved;
}

} // namespace tessera::ui::animation
