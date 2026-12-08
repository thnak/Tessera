// SPDX-License-Identifier: MIT

// `MenuGroup`, a labelled run of `MenuItem`s inside a `Menu` (Menu.tsx, docs/specs/components/Menu.md):
// a `group` named by `label` with the visible heading above its rows. The heading is not focusable.
// The group sits inside the Menu's roving group, so its items stay part of the one tab stop and the
// arrows run through them in tree order. Parts: `tmenu-group`, `tmenu-group-label`, from `menu.css`.

import { Children } from "tessera";

export type MenuGroupProps = { label: string; children: Children };

export function MenuGroup({ label, children }: MenuGroupProps) {
  return (
    <View role="group" aria-label={label} className="tmenu-group">
      <Text className="tmenu-group-label" aria-hidden={true}>{label}</Text>
      {children}
    </View>
  );
}
