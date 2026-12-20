// SPDX-License-Identifier: MIT
//
// The public layout seam. `layout` runs the formatting-context engine (ADR-143 slice 7): one
// `ctx::LayoutTree` per `LayoutEngine`, synced by node id across frames, with the per-node cache
// and the size-stable keep doing the incremental work. `layout_subtree` lays one subtree out in
// isolation through a fresh engine, because a subtree laid out on its own must not disturb the
// retained tree's shape.
//
// A stray table part (a `table-row` outside a table, docs/design/table-layout.md) is wrapped in an
// anonymous table before either path sees it, exactly as the Yoga-backed engine did.

#include "anonymous_table.hpp"
#include "context/context_engine.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

namespace tessera::ui::layout {
namespace {

const LayoutInput* find_input(const LayoutInput& root, std::uint64_t id) {
    if (root.id == id) {
        return &root;
    }
    for (const LayoutInput& child : root.children) {
        if (const LayoutInput* found = find_input(child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

struct LayoutEngine::Impl {
    Impl(std::shared_ptr<const text::TextMeasurer> text_measurer, std::size_t cache_capacity)
        : cache(std::make_shared<text::TextMeasureCache>(std::move(text_measurer), cache_capacity)),
          engine(*cache) {}

    std::shared_ptr<text::TextMeasureCache> cache;
    // `layout` is const but the engine is stateful by design: the store is the cache. `mutable` is
    // the honest spelling of that, and the engine is not shared across threads.
    mutable ctx::ContextEngine engine;
};

LayoutEngine::LayoutEngine(std::shared_ptr<const text::TextMeasurer> measurer,
                           std::size_t text_cache_capacity) {
    if (!measurer) {
        measurer = std::make_shared<text::StubTextMeasurer>();
    }
    impl_ = std::make_unique<Impl>(std::move(measurer), text_cache_capacity);
}

LayoutEngine::~LayoutEngine() = default;
LayoutEngine::LayoutEngine(LayoutEngine&&) noexcept = default;
LayoutEngine& LayoutEngine::operator=(LayoutEngine&&) noexcept = default;

LayoutResult LayoutEngine::layout(const LayoutInput& root, const LayoutViewport& viewport) const {
    if (!detail::has_stray_table_part(root)) {
        return impl_->engine.layout(root, viewport);
    }
    std::vector<std::uint64_t> anonymous;
    const LayoutInput wrapped = detail::wrap_stray_table_parts(root, anonymous);
    LayoutResult result = impl_->engine.layout(wrapped, viewport);
    detail::drop_anonymous_boxes(result, std::move(anonymous));
    return result;
}

void LayoutEngine::layout_update(LayoutResult& result, const LayoutInput& root,
                                 const LayoutViewport& viewport) const {
    if (detail::has_stray_table_part(root)) {
        // Anonymous table wrappers drop boxes after the walk, so the box list is not the store's:
        // no patching.
        result = layout(root, viewport);
        return;
    }
    impl_->engine.layout_update(result, root, viewport);
}

LayoutResult LayoutEngine::layout_subtree(const LayoutInput& root, std::uint64_t id,
                                          const LayoutViewport& viewport) const {
    const LayoutInput* subtree = find_input(root, id);
    if (subtree == nullptr) {
        return {};
    }
    if (!detail::has_stray_table_part(*subtree)) {
        return impl_->engine.layout_subtree(root, id, viewport);
    }
    std::vector<std::uint64_t> anonymous;
    const LayoutInput wrapped = detail::wrap_stray_table_parts(*subtree, anonymous);
    LayoutResult result = impl_->engine.layout_subtree(wrapped, id, viewport);
    detail::drop_anonymous_boxes(result, std::move(anonymous));
    return result;
}

std::shared_ptr<text::TextMeasureCache> LayoutEngine::text_cache() const {
    return impl_->cache;
}

LayoutNodeStats LayoutEngine::node_stats() const {
    const ctx::LayoutStoreStats stats = impl_->engine.stats();
    return LayoutNodeStats{stats.live_nodes, stats.peak_live_nodes, stats.node_bytes};
}

} // namespace tessera::ui::layout
