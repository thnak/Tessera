// SPDX-License-Identifier: MIT
//
// `useReducedMotion()` in the preview (docs/specs/jsx-subset-v1.md section 7.1, issue #1316): the
// viewer's `prefers-reduced-motion` is a field of the session's `MediaContext`, the one value
// `@media (prefers-reduced-motion: reduce)` and the animation runtime's clamp read, so the hook and
// the stylesheet cannot disagree. Split out of `scene_session.cpp`, which is at its size budget.

#include "scene_session.hpp"

namespace tessera::compiler::codegen::cli {

bool PreviewSession::set_reduced_motion(bool reduced) {
    if (!built_ || media_.prefers_reduced_motion == reduced) {
        return false; // the value is already in force: nothing to resolve, push or rebuild
    }
    ui::style::MediaContext next = media_;
    next.prefers_reduced_motion = reduced;
    // The sheet is re-resolved only when a `@media` answer can move, the rule `set_viewport` uses.
    if (options_.prepared.has_value() && options_.prepared->media_answer_can_change(media_, next)) {
        sheet_ = options_.prepared->resolve(next, &style_environment_);
        ++cascade_generation_;
    }
    media_ = next;
    (void)environment_.push("reduced_motion", reduced ? "true" : "false");
    // The preview evaluates the tree from its scope, and `rebuild()` reads the new value into it.
    rebuild();
    if (root_ != nullptr) {
        root_->mark_dirty(ui::Dirty::Layout | ui::Dirty::Paint | ui::Dirty::Render);
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli
