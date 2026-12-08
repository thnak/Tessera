// SPDX-License-Identifier: MIT

// `SidebarItem`, one destination of a `Sidebar` (Sidebar.tsx). It is controlled: the caller passes
// `selected` and switches the destination in `onSelect`. `icon` is an `<set>:<name>` icon name
// (required: the collapsed rail shows only the icon); `label` is the visible text and the accessible
// name. Parts: `tsbi`, `tsbi-icon`, `tsbi-label`, from `sidebar.css`.
//
// Accessibility: a focusable `button` named by `label` that reports `aria-current` ("page" when
// selected, otherwise "false") and `aria-disabled`. A click, Space and Enter select it. A disabled
// SidebarItem never calls `onSelect`.

import { Icon } from "./Icon";

export type SidebarItemProps = {
  label: string;
  icon: string;
  onSelect: () => void;
  selected?: boolean;
  disabled?: boolean;
};

export function SidebarItem({
  label,
  icon,
  onSelect,
  selected = false,
  disabled = false,
}: SidebarItemProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-current={selected ? "page" : "false"}
      aria-disabled={disabled}
      className={`tsbi ${selected ? "tsbi-on" : "tsbi-off"} ${disabled ? "tsbi-disabled" : "tsbi-enabled"}`}
      onClick={() => !disabled && onSelect()}
    >
      <Icon name={icon} />
      <Text className="tsbi-label">{label}</Text>
    </View>
  );
}
