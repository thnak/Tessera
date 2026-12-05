// SPDX-License-Identifier: MIT
//
// The host's half of `useBreakpoint()` (docs/specs/jsx-subset-v1.md section 7.1, issue #692): the
// size class is computed from the same `MediaContext` the `@media` evaluator reads, and pushed to
// every registered consumer after a size change. Split out of `host.cpp`, which is at its budget.

#include "host_impl.hpp"

namespace tessera::app {

ui::responsive::EnvironmentSet& AppHost::environment_values() {
    return impl_->environment;
}

ui::responsive::SizeClass AppHost::size_class() const {
    return ui::responsive::size_class_for(impl_->media_context);
}

void AppHost::Impl::push_size_class() {
    // The class comes from the media context, not from `config.width` directly: the context is what
    // the stylesheet's `@media` rules resolve against, so the hook and a breakpoint rule cannot
    // disagree about which side of 600 px the window is on.
    const ui::responsive::SizeClass next = ui::responsive::size_class_for(media_context);
    if (next == pushed_size_class) {
        return; // a resize inside one class costs nothing: no walk, no setter, no re-render
    }
    pushed_size_class = next;
    (void)environment.push("breakpoint", ui::responsive::size_class_name(next));
}

// The one place the host's reduced-motion flag reaches the media context (issue #1316). The OS
// setting arrives through `HostConfig::reduced_motion`, `set_appearance` or
// `set_reduced_motion`; all three end here, so `@media (prefers-reduced-motion: reduce)`, the
// animation clamp and `useReducedMotion()` read one value and cannot disagree.
void AppHost::Impl::set_reduced_motion_flag(bool reduced) {
    appearance.reduced_motion = reduced; // a later resize rebuilds the context from `appearance`
    if (media_context.prefers_reduced_motion != reduced) {
        const ui::style::MediaContext previous = media_context;
        media_context.prefers_reduced_motion = reduced;
        // Only a sheet with a rule gated on the flag needs the cascade re-resolved.
        if (base_prepared && media_answer_can_change(previous, media_context)) {
            apply_style_generation(ui::Dirty::Style | ui::Dirty::Paint | ui::Dirty::Render);
        }
    }
    if (reduced == pushed_reduced_motion) {
        return;
    }
    pushed_reduced_motion = reduced;
    (void)environment.push("reduced_motion", reduced ? "true" : "false");
}

} // namespace tessera::app
