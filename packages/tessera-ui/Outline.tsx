// SPDX-License-Identifier: MIT

// `Outline`, the in-page table of contents of the Instrument library (ADR-064 item 3, family
// Navigation, docs/specs/components/Outline.md): a labelled `navigation` landmark around a column of
// `OutlineItem`s (OutlineItem.tsx), one per heading of the page, beside an indicator track (a rule
// along the start edge) on which the active item draws its indicator. It owns no state: the caller
// keeps the active heading (from a scroll position, a route or a click) and marks one item
// `active`; the Outline does not observe scrolling (spec section 9). Parts: `tol` and
// `tol-track`, from `outline.css`.
//
// Accessibility: `role="navigation"` named by the required `label`. Items are Tab stops in order
// (a table of contents is a list of links, not a roving group).

import { Children } from "tessera";

export type OutlineProps = { label: string; children: Children };

export function Outline({ label, children }: OutlineProps) {
  return (
    <View role="navigation" aria-label={label} className="tol">
      <View className="tol-track">{children}</View>
    </View>
  );
}
