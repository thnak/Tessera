// SPDX-License-Identifier: MIT

// `ToolbarSeparator`, the hairline between two groups of a `Toolbar` (Toolbar.tsx). Purely visual:
// a `presentation` box hidden from the accessibility tree, never focusable. Parts: `ttb-sep`, from
// `toolbar.css`. Meaningful grouping belongs in a labelled `ToolbarGroup`.

export function ToolbarSeparator() {
  return <View role="presentation" aria-hidden={true} className="ttb-sep"></View>;
}
