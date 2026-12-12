// SPDX-License-Identifier: MIT

// `TopNavItem`, one destination of a `TopNav` (TopNav.tsx): a text label with an optional leading
// icon. Controlled: the caller passes `selected` and switches the destination in `onSelect`.
// Parts: `ttni`, `ttni-icon`, `ttni-label`, `ttni-on`/`ttni-off`, from `top-nav.css`.
//
// `hidden` (the owner's overflow cut, as in `CommandItem`) adds `ttni-hidden`, which is
// `visibility: hidden`: the item keeps its box for the owner's measurement walk but leaves paint,
// hit testing, focus and the accessibility tree while its destination lives in the bar's More
// menu (TopNav.tsx).
//
// Accessibility: a focusable `button` named by `label` that reports `aria-current` ("page" when
// selected, otherwise "false") and `aria-disabled`. A click, Space and Enter select it. A disabled
// item never calls `onSelect`.

import { Icon } from "./Icon";

export type TopNavItemProps = {
  label: string;
  onSelect: () => void;
  icon?: string;
  selected?: boolean;
  disabled?: boolean;
  hidden?: boolean;
};

export function TopNavItem({
  label,
  onSelect,
  icon = "",
  selected = false,
  disabled = false,
  hidden = false,
}: TopNavItemProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-current={selected ? "page" : "false"}
      aria-disabled={disabled}
      className={`ttni ${selected ? "ttni-on" : "ttni-off"} ${disabled ? "ttni-disabled" : "ttni-enabled"} ${hidden ? "ttni-hidden" : "ttni-shown"}`}
      onClick={() => !disabled && onSelect()}
    >
      {icon !== "" && <View className="ttni-icon"><Icon name={icon} /></View>}
      <Text className="ttni-label">{label}</Text>
    </View>
  );
}
