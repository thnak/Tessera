// SPDX-License-Identifier: MIT

// `SplitButton`, a primary action joined to a menu of its alternatives
// (docs/specs/components/SplitButton.md): a `Button` that runs `onPress`, and a `Menu` toggle named
// by `menuLabel` whose popup holds the `MenuItem`s written as children. Behavior is exactly
// Button's and Menu's; this component only joins them (`splitbutton.css` hides the Menu's visible
// trigger text, leaving its chevron). `variant` is `primary` or `secondary`; `disabled` disables
// both halves.
//
// Accessibility: a `group` named by `label`; two separate Tab stops, a `button` named by `label`
// and a `button` named by `menuLabel` with `aria-haspopup="menu"` and `aria-expanded`.

import { Children } from "tessera";
import { Button } from "./Button";
import { Menu } from "./Menu";

export type SplitButtonProps = {
  label: string;
  onPress: () => void;
  menuLabel?: string;
  variant?: string;
  size?: string;
  disabled?: boolean;
  children: Children;
};

export function SplitButton({
  label,
  onPress,
  menuLabel = "More options",
  variant = "primary",
  size = "md",
  disabled = false,
  children,
}: SplitButtonProps) {
  return (
    <View role="group" aria-label={label} className={`tsplit tsplit-${variant} tsplit-${size}`}>
      <Button
        label={label}
        variant={variant}
        size={size}
        disabled={disabled}
        onPress={() => onPress()}
      >
        <Text>{label}</Text>
      </Button>
      <Menu label={menuLabel} align="end" disabled={disabled}>{children}</Menu>
    </View>
  );
}
