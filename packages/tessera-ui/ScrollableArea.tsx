// SPDX-License-Identifier: MIT

// `ScrollableArea`, the tier-1 scroll container of the Instrument library (ADR-064 item 3,
// docs/specs/components/ScrollableArea.md). It wraps the `Scroll` intrinsic, which is the engine's
// only built-in scroll container: the engine paints the overlay scrollbar and drives the wheel and
// pointer (src/ui/scene/scrollbar.hpp, docs/specs/interaction-defaults-v1.md section 7.4), so this
// component adds the library's stable part names and a role, not a second scroll implementation.
//
// Parts: `viewport` (the scroll box), `content` (the inner column the caller's children ride), and
// `scrollbar` (the class the host reads to theme the engine-painted thumb). The caller keeps the
// scroll offset through the engine's own API; there is no state here.
//
// Accessibility: the `Scroll` intrinsic is a `scroll view`, focusable so a keyboard can scroll it
// (Enter/Space/arrows are the engine's). The wrapper draws no role of its own.

import { Children } from "tessera";

export type ScrollableAreaProps = {
  // A stable class the caller can target; the parts stay addressable through `::part`.
  className?: string;
  children: Children;
};

// The wrapper is vertical. `Scroll.axis` accepts a literal only (the same rule `role` follows), so
// a component cannot forward a prop into it; a caller that needs a horizontal or two-axis box uses
// `<Scroll axis="x">` directly. Section 9 of the spec records this, and it is why `axis` is not a
// prop here.
export function ScrollableArea({ className = "", children }: ScrollableAreaProps) {
  return (
    <Scroll axis="y" className={`tsca ${className}`}>
      <View part="content" className="tsca-content">
        {children}
      </View>
    </Scroll>
  );
}
