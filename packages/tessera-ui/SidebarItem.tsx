// SPDX-License-Identifier: MIT

// `SidebarItem`, one destination of a `Sidebar` (Sidebar.tsx). It is controlled: the caller passes
// `selected` and switches the destination in `onSelect`. `label` is the visible text and the
// accessible name. `icon` is an optional `<set>:<name>` icon name; the collapsed rail shows only the
// icon, and an item without one keeps its label there, cut to the rail's width, so no item is blank.
// `count` is an optional short text at the trailing edge (unread items, notes in a folder); it is a
// string so the caller formats it ("0", "99+"), and the empty default shows nothing. `level` (0 to 3,
// clamped) indents a nested destination. Parts: `tsbi`, `tsbi-label`, `tsbi-count`,
// `tsbi-level-<n>` and `tsbi-bare` (no icon), from `sidebar.css`.
//
// Accessibility: a focusable `button` named by `label` that reports `aria-current` ("page" when
// selected, otherwise "false") and `aria-disabled`. The count is its description
// (`aria-describedby`), so the name stays stable while the count changes. The indent is visual only:
// a `button` has no level, so a label that needs its parent to make sense should say so. A click,
// Space and Enter select it. A disabled SidebarItem never calls `onSelect`.

import { ClickEvent, useId } from "tessera";
import { Icon } from "./Icon";

export type SidebarItemProps = {
  label: string;
  icon?: string;
  count?: string;
  level?: int;
  onSelect: () => void;
  selected?: boolean;
  disabled?: boolean;
};

export function SidebarItem({
  label,
  icon = "",
  count = "",
  level = 0,
  onSelect,
  selected = false,
  disabled = false,
}: SidebarItemProps) {
  const countId = useId();
  const depth: int = clamp(level, 0, 3);
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-describedby={count !== "" ? countId : ""}
      aria-current={selected ? "page" : "false"}
      aria-disabled={disabled}
      className={`tsbi tsbi-level-${depth} ${icon === "" ? "tsbi-bare" : "tsbi-with-icon"} ${selected ? "tsbi-on" : "tsbi-off"} ${disabled ? "tsbi-disabled" : "tsbi-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onSelect();
      }}
    >
      {icon !== "" && <Icon name={icon} />}
      <Text className="tsbi-label">{label}</Text>
      {count !== "" && <Text id={countId} className="tsbi-count">{count}</Text>}
    </View>
  );
}
