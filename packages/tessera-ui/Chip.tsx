// SPDX-License-Identifier: MIT

// `Chip`, the compact toggleable filter of the Instrument library (issue #240, stage 1, ADR-047).
// It is controlled like `Checkbox`: the caller owns `selected` and flips it in `onToggle`. Parts:
// `tchip` and `tchip-label`, from `chip.css`; a selected Chip fills with the accent.
//
// Accessibility: a focusable `checkbox` named by `label` that reports `aria-checked` ("true" or
// "false") and `aria-disabled`; a click and Space toggle it (the runtime's keyboard click for a
// `checkbox`). A disabled Chip never calls `onToggle`. Removable chips are not part of this slice.

import { Children } from "tessera";

export type ChipProps = {
  label: string;
  selected?: boolean;
  onToggle: () => void;
  disabled?: boolean;
  children: Children;
};

export function Chip({ label, selected = false, onToggle, disabled = false, children }: ChipProps) {
  return (
    <View
      role="checkbox"
      tabIndex={0}
      aria-label={label}
      aria-checked={selected ? "true" : "false"}
      aria-disabled={disabled}
      className={`tchip ${selected ? "tchip-on" : "tchip-off"} ${disabled ? "tchip-disabled" : "tchip-enabled"}`}
      onClick={() => !disabled && onToggle()}
    >
      <View className="tchip-label">{children}</View>
    </View>
  );
}
