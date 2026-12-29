// SPDX-License-Identifier: MIT

// `FloatingActionButton`, the one primary action that floats over a screen
// (docs/specs/components/FloatingActionButton.md): a round icon button, or a pill with the label
// when `extended`. `placement` pins it to a corner of the nearest positioned ancestor
// (`bottom-end` default, `bottom-start`, `bottom-center`), or `inline` to place it with the caller's
// layout. `variant` is `primary` or `secondary`; `size` is `sm`, `md` or `lg`.
//
// Accessibility: `label` is required and names it (the glyph is decorative). A focusable `button`
// that reports `aria-disabled`; click, Enter and Space press it, a disabled one never calls
// `onPress`.

import { ClickEvent } from "tessera";
import { Icon } from "./Icon";

export type FloatingActionButtonProps = {
  label: string;
  icon: string;
  onPress: () => void;
  extended?: boolean;
  variant?: string;
  size?: string;
  placement?: string;
  disabled?: boolean;
};

export function FloatingActionButton({
  label,
  icon,
  onPress,
  extended = false,
  variant = "primary",
  size = "md",
  placement = "bottom-end",
  disabled = false,
}: FloatingActionButtonProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`tfab tfab-${variant} tfab-${size} tfab-${placement} ${extended ? "tfab-extended" : "tfab-round"} ${disabled ? "tfab-disabled" : "tfab-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onPress();
      }}
    >
      <Icon name={icon} size={size === "sm" ? "sm" : "md"} />
      {extended && <Text className="tfab-label">{label}</Text>}
    </View>
  );
}
