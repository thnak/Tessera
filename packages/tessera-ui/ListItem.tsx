// SPDX-License-Identifier: MIT

// `ListItem`, one row of a `List` (issue #240, stage 1, ADR-047). The row content is the Children
// slot. `selected` only highlights the row (accent edge and a raised surface); it is the caller's
// state and the row is not a control, so it takes no focus and has no callback. Parts: `tli`,
// `tli-on` and `tli-off`, from `list.css`.
//
// Accessibility: `role="listitem"` and nothing else. The engine has no `aria-current` prop, and
// `aria-selected` does not belong on a `listitem`, so `selected` is a visual highlight only; a list
// whose selection assistive technology must announce is a `listbox`, which waits for the Select
// popup model (#305).

import { Children } from "tessera";

export type ListItemProps = {
  selected?: boolean;
  children: Children;
};

export function ListItem({ selected = false, children }: ListItemProps) {
  return (
    <View
      role="listitem"
      className={`tli ${selected ? "tli-on" : "tli-off"}`}
    >
      {children}
    </View>
  );
}
