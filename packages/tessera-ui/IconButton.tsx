// SPDX-License-Identifier: MIT

// `IconButton`, the square icon-only action of the Instrument library (issue #240, stage 1,
// ADR-047). It is the `Button` contract (Button.tsx) around an `Icon`: variants `ghost` (default),
// `secondary`, `primary` and `danger`, sizes `md` and `sm`, a disabled state, theme tokens only
// (`iconbutton.css`, parts `tibtn`). The glyph takes the button's text color.
//
// Accessibility: `label` is required and is the accessible name (the glyph itself is decorative),
// so an icon-only control is never nameless. A focusable `button` that reports `aria-disabled`;
// a click, Space and Enter press it (the runtime synthesizes the keyboard click) and a disabled
// IconButton never calls `onPress`. A pointer press styles it through `:active`.

import { ClickEvent } from "tessera";
import { Icon } from "./Icon";

export type IconButtonProps = {
  label: string;
  icon: string;
  onPress: () => void;
  variant?: string;
  size?: string;
  disabled?: boolean;
};

export function IconButton({
  label,
  icon,
  onPress,
  variant = "ghost",
  size = "md",
  disabled = false,
}: IconButtonProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tibtn tibtn-${variant} tibtn-${size} ${disabled ? "tibtn-disabled" : "tibtn-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onPress();
      }}
    >
      <Icon name={icon} size={size === "sm" ? "sm" : "md"} />
    </View>
  );
}
