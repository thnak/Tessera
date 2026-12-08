// SPDX-License-Identifier: MIT

// `BottomNavigation`, the phone-style primary navigation bar of the Instrument library (issue #240,
// ADR-047): a `navigation` landmark holding 3 to 5 `BottomNavigationItem`s
// (BottomNavigationItem.tsx) that share the width. It owns no state: the caller keeps the selected
// item. Parts and look: `bottom-navigation.css` (`tbnav`).
//
// Safe area: the bar stays out of the home indicator, gesture bar and side cutouts by carrying the
// `SafeArea` class tokens itself (SafeArea.tsx, docs/specs/safe-area-v1.md): the host writes the
// bottom, left and right insets as padding, so the bar's background still reaches the window edge.
// It restates the tokens instead of wrapping `SafeArea` because a component cannot forward its
// `{children}` slot into another component's slot (ir-v1.md section 3.4).
//
// Accessibility: `role="navigation"` named by the required `label`. Items are Tab stops in order.

import { Children } from "tessera";

export type BottomNavigationProps = { label: string; children: Children };

export function BottomNavigation({ label, children }: BottomNavigationProps) {
  return (
    <View
      role="navigation"
      aria-label={label}
      className="tbnav tsafe safe-edges-bottom+left+right safe-sources-system-bars+cutout+gestures safe-min-0 safe-mode-padding"
    >
      {children}
    </View>
  );
}
