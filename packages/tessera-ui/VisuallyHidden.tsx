// SPDX-License-Identifier: MIT

// `VisuallyHidden`, text for assistive technology only (issue #240, stage 1, ADR-047). Its children
// take no room and paint nothing but stay in the accessibility tree, so an icon-only control can be
// named in document order ("Close", "3 unread"). Parts: `tvh` from `visually-hidden.css`.
//
// Accessibility: it carries no role and is not focusable; its text is read in place. Do not hide
// something a sighted keyboard user needs: a focusable child would be invisible when focused.

import { Children } from "tessera";

export type VisuallyHiddenProps = { children: Children };

export function VisuallyHidden({ children }: VisuallyHiddenProps) {
  return <View className="tvh">{children}</View>;
}
