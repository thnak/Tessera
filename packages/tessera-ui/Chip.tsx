// SPDX-License-Identifier: MIT

// `Chip`, the compact toggleable filter of the Instrument library (issue #240, stage 1, ADR-047).
// It is controlled like `Checkbox`: the caller owns `selected` and flips it in `onToggle`. Parts:
// `tchip`, `tchip-main`, `tchip-label` and `tchip-remove`, from `chip.css`; a selected Chip fills with
// the accent.
//
// Accessibility: a focusable `checkbox` named by `label` that reports `aria-checked` ("true" or
// "false") and `aria-disabled`; a click and Space toggle it (the runtime's keyboard click for a
// `checkbox`). A disabled Chip never calls `onToggle`.
//
// Removal (issue #1077): `removable` shows a trailing `button` named `removeLabel` ("Remove" by
// default, so a page passes "Remove Bug"; the glyph is a text multiplication sign, decorative); a click, Enter and Space call `onRemove` and the caller
// stops rendering the Chip. The button is a sibling of the checkbox, not nested in it, so the two
// controls never share an accessible name or a hit target. A disabled Chip never calls `onRemove`.

import { Children } from "tessera";

export type ChipProps = {
  label: string;
  selected?: boolean;
  onToggle: () => void;
  disabled?: boolean;
  removable?: boolean;
  removeLabel?: string;
  onRemove?: () => void;
  children: Children;
};

export function Chip({
  label,
  selected = false,
  onToggle,
  disabled = false,
  removable = false,
  removeLabel = "Remove",
  onRemove,
  children,
}: ChipProps) {
  return (
    <View
      className={`tchip ${selected ? "tchip-on" : "tchip-off"} ${disabled ? "tchip-disabled" : "tchip-enabled"}`}
    >
      <View
        role="checkbox"
        tabIndex={0}
        aria-label={label}
        aria-checked={selected ? "true" : "false"}
        aria-disabled={disabled}
        className="tchip-main"
        onClick={() => !disabled && onToggle()}
      >
        <View className="tchip-label">{children}</View>
      </View>
      {removable && (
        <View
          role="button"
          tabIndex={0}
          aria-label={removeLabel}
          aria-disabled={disabled}
          className="tchip-remove"
          onClick={() => !disabled && onRemove()}
        >
          <Text>×</Text>
        </View>
      )}
    </View>
  );
}
