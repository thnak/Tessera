// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace tessera::ui::paint {

// Fans one node's paint slot out to several NodePaintHooks (ADR-135: more than one figure host can
// occupy a window). Hooks are borrowed, never owned; the vector grows only at add(), so a paint
// allocates nothing. Registration dedupes by pointer identity, like FramePipeline::add_tick_host.
//
// Order contract: registered hooks paint in registration order, then the optional direct hook
// (`set_direct`) paints last. The direct slot is what FramePipeline::set_node_paint_hook fills, so
// the legacy single-hook path is byte-identical when nothing was added, and a caller migrating to
// add() gets a deterministic order independent of when the direct hook was installed.
class PaintHookMux final : public NodePaintHook {
public:
    // Borrowed. Returns false when `hook` is already registered (pointer identity), leaving the
    // order unchanged.
    [[nodiscard]] bool add(NodePaintHook& hook) {
        if (std::find(hooks_.begin(), hooks_.end(), &hook) != hooks_.end()) {
            return false;
        }
        hooks_.push_back(&hook);
        return true;
    }

    // Returns false when `hook` was not registered. The caller must remove before it is destroyed.
    [[nodiscard]] bool remove(const NodePaintHook& hook) noexcept {
        const auto found =
            std::find_if(hooks_.begin(), hooks_.end(),
                         [&hook](const NodePaintHook* candidate) { return candidate == &hook; });
        if (found == hooks_.end()) {
            return false;
        }
        hooks_.erase(found);
        return true;
    }

    // The single borrowed hook painted after every registered one; null clears.
    void set_direct(const NodePaintHook* hook) noexcept {
        direct_ = hook;
    }

    [[nodiscard]] const NodePaintHook* direct() const noexcept {
        return direct_;
    }

    // Registered hook count; the direct hook is deliberately not counted (see the order contract).
    [[nodiscard]] std::size_t size() const noexcept {
        return hooks_.size();
    }

    // True when this mux would call anything. The pipeline passes null to PaintContext otherwise,
    // so a scene with no hosted nodes keeps the legacy allocation- and call-free path.
    [[nodiscard]] bool empty() const noexcept {
        return hooks_.empty() && direct_ == nullptr;
    }

    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            PaintSink& sink) const override {
        for (const NodePaintHook* hook : hooks_) {
            hook->paint_node_content(node, border_box, opacity, sink);
        }
        if (direct_ != nullptr) {
            direct_->paint_node_content(node, border_box, opacity, sink);
        }
    }

    // Reaches the registered hooks; the direct hook's owner releases its own objects.
    void on_device_lost() override {
        for (NodePaintHook* hook : hooks_) {
            hook->on_device_lost();
        }
    }

private:
    std::vector<NodePaintHook*> hooks_;
    const NodePaintHook* direct_ = nullptr;
};

} // namespace tessera::ui::paint
