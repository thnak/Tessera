// SPDX-License-Identifier: MIT

// `NavHeadingMenuItem`, one destination of a `NavHeadingMenu` (NavHeadingMenu.tsx): an optional
// icon, a label and an optional one-line description. `label` is the accessible name (what typeahead
// matches). By default it is drawn as text; with `customLabel` the Children slot is drawn in its
// place (a caller-rendered label: a styled run, a badge beside the text) and `label` stays the name.
// Presentational: an activation (click, Enter or Space; the engine turns Enter and Space on a
// `menuitem` into a click) calls `onSelect` once and a disabled item never calls it. The menu closes
// itself when the click bubbles to its panel; a disabled item stops its click so the menu stays open.
// `current` marks the page the user is on. Parts: `tnhm-item`, `tnhm-item-icon`, `tnhm-item-text`,
// `tnhm-item-label`, `tnhm-item-custom` and `tnhm-item-description`, from `nav-heading-menu.css`.
//
// Accessibility: a focusable `menuitem` named by `label` that reports `aria-disabled` and
// `aria-current` ("page" when current, otherwise "false"); a disabled item is skipped by the arrow
// keys. The description is `aria-describedby` text, never the only name.

import { Children, ClickEvent, useId } from "tessera";
import { Icon } from "./Icon";

export type NavHeadingMenuItemProps = {
  label: string;
  description?: string;
  icon?: string;
  current?: boolean;
  disabled?: boolean;
  customLabel?: boolean;
  onSelect?: () => void;
  children: Children;
};

export function NavHeadingMenuItem({
  label,
  description = "",
  icon = "",
  current = false,
  disabled = false,
  customLabel = false,
  onSelect,
  children,
}: NavHeadingMenuItemProps) {
  const descId = useId();
  return (
    <View
      role="menuitem"
      tabIndex={0}
      aria-label={label}
      aria-describedby={descId}
      aria-current={current ? "page" : "false"}
      aria-disabled={disabled}
      className={`tnhm-item ${current ? "tnhm-item-on" : "tnhm-item-off"} ${disabled ? "tnhm-item-disabled" : "tnhm-item-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onSelect && onSelect();
      }}
    >
      {icon !== "" && <View className="tnhm-item-icon"><Icon name={icon} /></View>}
      <View className="tnhm-item-text">
        {!customLabel && <Text className="tnhm-item-label">{label}</Text>}
        {customLabel && <View className="tnhm-item-custom">{children}</View>}
        {description !== "" && (
          <Text id={descId} className="tnhm-item-description">{description}</Text>
        )}
      </View>
    </View>
  );
}
