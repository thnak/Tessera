// SPDX-License-Identifier: MIT

// `TabBarMoreItem`, one row of a `TabBarMoreList` (TabBarMoreList.tsx): an icon, a label and a
// trailing chevron. Controlled: the caller passes `selected` and switches the destination in
// `onSelect`. Parts: `ttbmi`, `ttbmi-icon`, `ttbmi-label` and `ttbmi-chevron`, from
// `tab-bar-more-list.css`.
//
// Accessibility: a focusable `button` named by `label` that reports `aria-current` ("page" when
// selected, otherwise "false") and `aria-disabled`. A click, Space and Enter select it. A disabled
// row never calls `onSelect`. The chevron is `aria-hidden`.

import { ClickEvent } from "tessera";
import { Icon } from "./Icon";

export type TabBarMoreItemProps = {
  label: string;
  icon: string;
  onSelect: () => void;
  selected?: boolean;
  disabled?: boolean;
};

export function TabBarMoreItem({
  label,
  icon,
  onSelect,
  selected = false,
  disabled = false,
}: TabBarMoreItemProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-current={selected ? "page" : "false"}
      aria-disabled={disabled}
      className={`ttbmi ${selected ? "ttbmi-on" : "ttbmi-off"} ${disabled ? "ttbmi-disabled" : "ttbmi-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onSelect();
      }}
    >
      <View className="ttbmi-icon"><Icon name={icon} /></View>
      <Text className="ttbmi-label">{label}</Text>
      <Text className="ttbmi-chevron" aria-hidden={true}>{">"}</Text>
    </View>
  );
}
