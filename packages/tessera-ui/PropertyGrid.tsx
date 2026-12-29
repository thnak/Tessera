// SPDX-License-Identifier: MIT

// `PropertyGrid`, the name and editor list of an inspector (docs/specs/components/PropertyGrid.md).
// The Children slot holds `PropertyGroup`s and `PropertyRow`s; each row's own slot is the editor, so
// any library input (or plain text for a read-only value) is an editor and owns its value and keys.
// It keeps no data and no state. Parts: `tpgr`, from `property-grid.css`.
//
// Accessibility: a `group` named by `label`. It is not an ARIA `grid`: the editors are ordinary
// controls reached with Tab, and their arrow keys stay theirs.

import { Children } from "tessera";

export type PropertyGridProps = { label: string; children: Children };

export function PropertyGrid({ label, children }: PropertyGridProps) {
  return (
    <View role="group" aria-label={label} className="tpgr">
      {children}
    </View>
  );
}
