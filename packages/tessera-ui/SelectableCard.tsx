// SPDX-License-Identifier: MIT

// `SelectableCard`, a Card that is chosen on and off (docs/specs/components/SelectableCard.md,
// catalogue container.md): a plan tile, a theme swatch. It is the `ToggleButton` contract on a card
// surface: uncontrolled by default, controlled with `controlled` and `selected`. For exactly one
// of several cards use `SelectableCardGroup`. Parts: `tsc`, `tsc-on`, `tsc-content`, from
// `card-action.css`; the chosen state is also a text-free border change, never color alone is
// required to read it because the role reports it.
//
// Accessibility: a focusable `checkbox` named by `label` that reports `aria-checked` and
// `aria-disabled`; a click, Space and Enter toggle it; a disabled card never changes or reports.

import { Children, useState } from "tessera";

export type SelectableCardProps = {
  label: string;
  selected?: boolean;
  defaultSelected?: boolean;
  controlled?: boolean;
  onChange?: (selected: bool) => void;
  disabled?: boolean;
  children: Children;
};

export function SelectableCard({
  label,
  selected = false,
  defaultSelected = false,
  controlled = false,
  onChange,
  disabled = false,
  children,
}: SelectableCardProps) {
  const [own, setOwn] = useState<boolean>(defaultSelected);
  const on = controlled ? selected : own;
  return (
    <View
      role="checkbox"
      tabIndex={0}
      aria-label={label}
      aria-checked={on}
      aria-disabled={disabled}
      className={`tsc ${disabled ? "tsc-disabled" : on ? "tsc-on" : "tsc-off"}`}
      onClick={() => {
        !disabled && onChange(!on);
        !disabled && setOwn(!on);
      }}
    >
      <View className="tsc-content">{children}</View>
    </View>
  );
}
