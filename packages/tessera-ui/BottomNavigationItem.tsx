// SPDX-License-Identifier: MIT

// `BottomNavigationItem`, one destination of a `BottomNavigation` (BottomNavigation.tsx): an icon
// over a short label. Controlled: the caller passes `selected` and switches the destination in
// `onSelect`. `icon` is an `<set>:<name>` icon name. Parts: `tbni`, `tbni-icon`, `tbni-label`,
// from `bottom-navigation.css`.
//
// Accessibility: a focusable `button` named by `label` that reports `aria-current` ("page" when
// selected, otherwise "false") and `aria-disabled`. A click, Space and Enter select it. A disabled
// item never calls `onSelect`.

import { ClickEvent } from "tessera";
import { Icon } from "./Icon";

export type BottomNavigationItemProps = {
  label: string;
  icon: string;
  onSelect: () => void;
  selected?: boolean;
  disabled?: boolean;
};

export function BottomNavigationItem({
  label,
  icon,
  onSelect,
  selected = false,
  disabled = false,
}: BottomNavigationItemProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-current={selected ? "page" : "false"}
      aria-disabled={disabled}
      className={`tbni ${selected ? "tbni-on" : "tbni-off"} ${disabled ? "tbni-disabled" : "tbni-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onSelect();
      }}
    >
      <Icon name={icon} />
      <Text className="tbni-label">{label}</Text>
    </View>
  );
}
