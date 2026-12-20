// SPDX-License-Identifier: MIT
//
// Runs the formatting-context layer over a public `LayoutInput` tree and emits a `LayoutResult`
// (ADR-143 slice 3: flex and leaf contexts, used by the parity harness; slice 7 replaces the
// public `LayoutEngine` implementation with this path).

#pragma once

#include "context/context_counters.hpp"
#include "tessera/ui/layout/layout_engine.hpp"

#include <cstdint>
#include <memory>

namespace tessera::ui::text {
class TextMeasureCache;
}

namespace tessera::ui::layout::ctx {

class LayoutTree;

// Lays `root` out like `LayoutEngine::layout` (root page rules, fractional boxes, text-fit fact),
// using `cache` for text measurement. A fresh layout tree is built per call.
[[nodiscard]] LayoutResult layout_with_contexts(const LayoutInput& root,
                                                const LayoutViewport& viewport,
                                                text::TextMeasureCache& cache);

// The retained context engine (ADR-143 slice 3): one `LayoutTree` reused across `layout_update`
// calls. `layout` starts from scratch; `layout_subtree` lays a subtree out in isolation.
class ContextEngine {
public:
    explicit ContextEngine(text::TextMeasureCache& cache);
    ~ContextEngine();
    ContextEngine(const ContextEngine&) = delete;
    ContextEngine& operator=(const ContextEngine&) = delete;

    [[nodiscard]] LayoutResult layout(const LayoutInput& root, const LayoutViewport& viewport);
    void layout_update(LayoutResult& result, const LayoutInput& root,
                       const LayoutViewport& viewport);
    [[nodiscard]] LayoutResult layout_subtree(const LayoutInput& root, std::uint64_t id,
                                              const LayoutViewport& viewport);

    [[nodiscard]] ContextCounters& counters() noexcept;
    [[nodiscard]] const ContextCounters& counters() const noexcept;

private:
    void reset_tree();
    void sync_and_lay_out(LayoutResult& result, const LayoutInput& root,
                          const LayoutViewport& viewport);

    std::unique_ptr<LayoutTree> tree_;
    text::TextMeasureCache* cache_ = nullptr;
    std::uint32_t pass_ = 0;
};

} // namespace tessera::ui::layout::ctx
