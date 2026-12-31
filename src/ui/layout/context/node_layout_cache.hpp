// SPDX-License-Identifier: MIT
//
// The one per-node layout cache (ADR-143 section 3.4): the last `PerformLayout` result, plus a
// small set of `ComputeSize` results. Replaces the old engine's measurement cache, the retained
// layout digest, the text measure cache's per-node role and each engine's local item memo.
//
// Two rules from the prior art: a `PerformLayout` result also answers a `ComputeSize` query with
// the same key (a full layout implies the size), and a `ComputeSize` result never answers a
// `PerformLayout` query (it stored no child layout).
//
// Slots: the final one, two measure slots inline, and fourteen more in a lazily allocated overflow
// block, so a leaf or an ordinary container that is measured with one or two keys never allocates
// (the same budget as the old engine's patch 4). Sixteen measure slots is the count the old
// vendored engine kept (`NodeMeasureOverflow::MaxCachedMeasurements`): a clean wide container (the
// benchmark's 2 338-row list) is probed with nine distinct constraints per frame while an ancestor
// is laid out, and a smaller cache evicts them in rotation and re-runs the whole container every
// frame (ADR-143 section 13). When all sixteen measure slots are taken the oldest is replaced.

#pragma once

#include "context/context_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace tessera::ui::layout::ctx {

class NodeLayoutCache {
public:
    static constexpr std::size_t kInlineMeasureSlots = 2;
    static constexpr std::size_t kOverflowMeasureSlots = 14;
    static constexpr std::size_t kMeasureSlots = kInlineMeasureSlots + kOverflowMeasureSlots;

    NodeLayoutCache() = default;
    NodeLayoutCache(NodeLayoutCache&&) noexcept = default;
    NodeLayoutCache& operator=(NodeLayoutCache&&) noexcept = default;
    NodeLayoutCache(const NodeLayoutCache&) = delete;
    NodeLayoutCache& operator=(const NodeLayoutCache&) = delete;

    // The stored output that answers `key` for `mode`, or null. `PerformLayout` looks at the
    // final slot only; `ComputeSize` looks at the final slot, then the measure slots.
    [[nodiscard]] const ContextOutput* lookup(const ContextKey& key, RunMode mode) const noexcept;

    // The measure slots only (never the final layout slot): a child-dirty node's descendant edit
    // may have moved its size, so the final entry is not trusted, but a measurement stored after
    // the edit (the invalidate that marked the node cleared every ancestor's measure slots) is.
    [[nodiscard]] const ContextOutput* lookup_measure_only(const ContextKey& key) const noexcept;

    // the old engine's measure-func cache rule (`canUseCachedMeasurement`) applied to the stored
    // measure slots: a result measured under a looser or equal constraint is valid for `input`,
    // even though its key differs. Only the leaf context uses it, because a leaf's output is a pure
    // function of the measurement constraints; a container's is not (its children were never
    // placed). `margin_row`/`margin_column` are the node's resolved margins: The old engine
    // compares the border-box available size (available space minus margin) with the last result.
    [[nodiscard]] const ContextOutput*
    lookup_compatible_measure(const ContextInput& input, float margin_row,
                              float margin_column) const noexcept;

    // Records a result. `PerformLayout` replaces the final slot; `ComputeSize` fills a measure
    // slot (the one with the same key, else a free one, else the oldest).
    void store(const ContextKey& key, RunMode mode, const ContextOutput& output);

    // Forgets every entry. The overflow block, if allocated, is kept for reuse (`shrink` frees it).
    void clear() noexcept;
    // Forgets the measure entries but keeps the final layout (the size-stable keep reads it). A
    // descendant edit calls this on every ancestor, so a later measurement cannot be stale.
    void clear_measures() noexcept;
    void shrink() noexcept;

    [[nodiscard]] bool has_final() const noexcept {
        return final_.used;
    }
    // The key of the last `PerformLayout` result, or null when none is stored.
    [[nodiscard]] const ContextKey* final_key() const noexcept {
        return final_.used ? &final_.key : nullptr;
    }
    [[nodiscard]] std::size_t measure_count() const noexcept;
    [[nodiscard]] bool has_overflow() const noexcept {
        return overflow_ != nullptr;
    }
    [[nodiscard]] bool empty() const noexcept {
        return !final_.used && measure_count() == 0;
    }

    // The node's min-content width (context/min_content.hpp), negative when not computed. Both
    // `clear` and `clear_measures` drop it: any edit at or below the node can change it.
    [[nodiscard]] float min_content_width() const noexcept {
        return min_content_width_;
    }
    void set_min_content_width(float width) noexcept {
        min_content_width_ = width;
    }

private:
    struct Slot {
        ContextKey key;
        bool used = false;
        ContextOutput output;
    };
    using Overflow = std::array<Slot, kOverflowMeasureSlots>;

    [[nodiscard]] Slot* measure_slot(std::size_t index) noexcept;
    [[nodiscard]] const Slot* measure_slot(std::size_t index) const noexcept;

    Slot final_;
    std::array<Slot, kInlineMeasureSlots> inline_;
    std::unique_ptr<Overflow> overflow_;
    // The next measure slot to replace once all are taken (round robin = oldest first).
    std::uint8_t cursor_ = 0;
    float min_content_width_ = -1.0f;
};

} // namespace tessera::ui::layout::ctx
