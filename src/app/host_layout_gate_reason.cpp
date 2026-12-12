// SPDX-License-Identifier: MIT
//
// The layout gate's bookkeeping (issue #735): the end-of-frame retained-input dirt
// rememberance and the decline-reason names for diagnostics. Split out of
// `host_layout_gate.cpp`, which was over its source-size budget after the
// container-units wiring (#1673) landed in it.

#include "host_impl.hpp"

namespace tessera::app {

void AppHost::Impl::note_frame_end() {
    // The flags are about to be cleared. If dirt the layout input never saw goes with them, the
    // retained input is behind the scene: remember which nodes carry it so the next pass rebuilds
    // just those, or rebuild whole when there are too many to track.
    if (!input_reuse.built_this_frame && ui::has_any(root.subtree_dirty(), kInputDirt)) {
        if (!remember_input_dirt(root, input_reuse)) {
            input_reuse.stale = true;
            input_reuse.pending_roots.clear();
            input_reuse.pending_path.clear();
        }
    }
    input_reuse.built_this_frame = false;
}

const char* AppHost::layout_gate_reason() const {
    switch (impl_->layout_gate) {
    case Impl::LayoutGate::None:
        return "None";
    case Impl::LayoutGate::NoPreviousLayout:
        return "NoPreviousLayout";
    case Impl::LayoutGate::LayoutDirt:
        return "LayoutDirt";
    case Impl::LayoutGate::ShapeChanged:
        return "ShapeChanged";
    case Impl::LayoutGate::ViewportChanged:
        return "ViewportChanged";
    case Impl::LayoutGate::SafeAreaChanged:
        return "SafeAreaChanged";
    case Impl::LayoutGate::StyleMoved:
        return "StyleMoved";
    case Impl::LayoutGate::NotSubtreeLocal:
        return "NotSubtreeLocal";
    case Impl::LayoutGate::TreeRebuilt:
        return "TreeRebuilt";
    case Impl::LayoutGate::ContainerUnits:
        return "ContainerUnits";
    }
    return "?";
}

} // namespace tessera::app
