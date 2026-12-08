// SPDX-License-Identifier: MIT

// `ToolbarGroup`, a named cluster of related controls inside a `Toolbar` (Toolbar.tsx), for example
// the text-style toggles. Parts: `ttb-group`, from `toolbar.css`.
//
// Accessibility: `role="group"` named by the required `label`. The controls inside stay in the
// enclosing toolbar's roving focus.

import { Children } from "tessera";

export type ToolbarGroupProps = { label: string; children: Children };

export function ToolbarGroup({ label, children }: ToolbarGroupProps) {
  return (
    <View role="group" aria-label={label} className="ttb-group">
      {children}
    </View>
  );
}
