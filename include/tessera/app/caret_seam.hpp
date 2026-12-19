// SPDX-License-Identifier: MIT
//
// The generated-component caret seam (issue #1273, docs/specs/text-editing-v1.md section 12).
//
// A controlled `TextInput`/`TextArea` owns one `TextInputRuntime`, which `attach(node)` registers
// on the node itself (`Node::text_runtime`). The runtime holds the decoration paint reads; the host
// owns the blink clock - it ticks `CaretBlink`, pushes the phase into the runtime and republishes
// the decoration. What was missing (#1273) is the link from the window's scene root to the runtime
// of the focused field: nothing told the host that a caret existed or where to push the phase.
//
// This seam closes that link by walking the scene tree: the node of a focused, editable field with
// a collapsed selection names its runtime, and that runtime is the blink target. A tree walk
// reaches a field nested in any number of components (`App > Shell > Sidebar > field`) with no
// codegen accessor and no per-component flattening.
//
// `caret_active` answers `WindowOptions::caret_active` once per driver iteration; the driver then
// asks `find()` for the field to push the phase into. An unfocused tree names no target, so the
// blink stays inactive and the window presents nothing (ADR-019: static UI idles). Neither call
// allocates.

#pragma once

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <array>
#include <cstddef>

namespace tessera::app {

// Answers the driver's caret questions from one or more scene roots (normally the window's single
// root). Nodes are borrowed and must outlive the seam. The seam is stateless between calls - every
// `find()` walks the tree - so a focus move between two fields, or a field appearing or leaving, is
// picked up without the app re-binding anything.
class CaretSeam {
public:
    static constexpr std::size_t kMaxRoots = 4;

    CaretSeam() = default;
    explicit CaretSeam(ui::Node& root) {
        add_root(root);
    }

    // Adds a root to the search set. Ignored past the cap (the driver never offers that many).
    void add_root(ui::Node& root) noexcept {
        if (root_count_ < kMaxRoots) {
            roots_[root_count_] = &root;
            ++root_count_;
        }
    }

    // The runtime of the focused, editable field with a collapsed selection, or null when none. The
    // first match in tree order wins; two fields cannot hold focus at once.
    [[nodiscard]] ui::text::TextInputRuntime* find() const noexcept {
        for (std::size_t i = 0; i < root_count_; ++i) {
            if (ui::text::TextInputRuntime* found = find_in(*roots_[i])) {
                return found;
            }
        }
        return nullptr;
    }

    // Answers `WindowOptions::caret_active`: true while a blinkable field exists. Install as
    // `options.caret_active` with `options.caret_active_user = this`.
    static bool caret_active(void* user) noexcept {
        const auto* self = static_cast<const CaretSeam*>(user);
        return self != nullptr && self->find() != nullptr;
    }

    // Answers `WindowOptions::caret_target_fn`: the field to push the blink phase into this
    // iteration. Null when no field is blinkable, which keeps the blink internal.
    static ui::text::TextInputRuntime* caret_target(void* user) noexcept {
        const auto* self = static_cast<const CaretSeam*>(user);
        return self != nullptr ? self->find() : nullptr;
    }

    // Fills `options.caret_active` and `options.caret_target_fn` from this seam, so a caller wires
    // the whole caret with one line. The seam must outlive the window host.
    template<typename Options> void install(Options& options) noexcept {
        options.caret_active = &CaretSeam::caret_active;
        options.caret_active_user = this;
        options.caret_target_fn = &CaretSeam::caret_target;
        options.caret_target_user = this;
    }

private:
    // Depth-first, pre-order search. A field is any node that carries an attached runtime and holds
    // `Focus`; the controller decides the rest (read-only, a live selection veto the blink).
    [[nodiscard]] static ui::text::TextInputRuntime* find_in(const ui::Node& node) noexcept {
        if (node.text_runtime() != nullptr &&
            ui::style::has_state(node.pseudo_state(), ui::style::PseudoState::Focus)) {
            auto* runtime = static_cast<ui::text::TextInputRuntime*>(node.text_runtime());
            // `true` for focused: the bit test above is the focus check, and `caret_blink_active`
            // is the single place read-only and a live selection veto the blink.
            if (runtime->controller().caret_blink_active(true)) {
                return runtime;
            }
        }
        for (const auto& child : node.live_children()) {
            if (child != nullptr) {
                if (ui::text::TextInputRuntime* found = find_in(*child)) {
                    return found;
                }
            }
        }
        return nullptr;
    }

    std::array<ui::Node*, kMaxRoots> roots_{};
    std::size_t root_count_ = 0;
};

} // namespace tessera::app
