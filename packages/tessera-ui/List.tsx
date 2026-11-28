// SPDX-License-Identifier: MIT

// `List`, the vertical list container of the Instrument library (issue #240, stage 1, ADR-047):
// a named `list` whose rows are `ListItem`s in the Children slot, drawn as a bordered, divided
// column. It is presentational and owns no state. Parts: `tlst` (and `tli` for each item), from
// `list.css`, theme tokens only.
//
// Accessibility: `role="list"` named by `label`; each `ListItem` is a `listitem`, so a screen
// reader announces the position and the count. Selection, roving focus and virtualization wait for
// the ScrollView decision (#214); a list taller than its parent grows.

import { Children } from "tessera";

export type ListProps = {
  label: string;
  children: Children;
};

export function List({ label, children }: ListProps) {
  return (
    <View role="list" aria-label={label} className="tlst">
      {children}
    </View>
  );
}
