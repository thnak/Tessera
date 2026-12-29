// SPDX-License-Identifier: MIT

// `NavIcon`, an icon-only navigation destination of the Instrument library (ADR-064 item 3, family
// Navigation, docs/specs/components/NavIcon.md): a square container around one `Icon`, the compact
// form of a `SidebarItem` for a rail or a top bar. Controlled: the caller passes `selected` and
// switches the destination in `onSelect`. `label` is required and is the accessible name (the glyph
// is decorative), so an icon-only destination is never nameless. Parts: `tnic`, `tnic-icon`, from
// `nav-icon.css`.
//
// Accessibility: a focusable `button` named by `label` that reports `aria-current` ("page" when
// selected, otherwise "false") and `aria-disabled`. A click, Space and Enter select it. A disabled
// NavIcon never calls `onSelect`.

import { ClickEvent } from "tessera";
import { Icon } from "./Icon";

export type NavIconProps = {
  label: string;
  icon: string;
  onSelect: () => void;
  selected?: boolean;
  disabled?: boolean;
};

export function NavIcon({
  label,
  icon,
  onSelect,
  selected = false,
  disabled = false,
}: NavIconProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-current={selected ? "page" : "false"}
      aria-disabled={disabled}
      className={`tnic ${selected ? "tnic-on" : "tnic-off"} ${disabled ? "tnic-disabled" : "tnic-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onSelect();
      }}
    >
      <View className="tnic-icon"><Icon name={icon} /></View>
    </View>
  );
}
