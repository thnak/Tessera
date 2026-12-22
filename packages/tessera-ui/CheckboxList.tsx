// SPDX-License-Identifier: MIT

// `CheckboxList`, the labelled group of checkboxes built from an options list (ADR-064 tier 3,
// docs/specs/components/CheckboxList.md). `RadioOptions` is the single-choice sibling: it owns the
// selection because one value is a scalar (`int`). A multi-choice list is not, and V1 has no list
// state update (`#1091`, ADR-066 item 3), so this form is **uncontrolled per row**: each `Checkbox`
// owns its own `defaultChecked`/`useState`, and the group only reports the row that changed through
// `onToggle(index)`. A caller that needs the whole set reads its own data back through
// `onToggle`; there is no list state to seed in V1, so `checkedIndex` seeds exactly one row.
//
// Accessibility: the group is a `group` named by `label`; each row is the ordinary focusable
// `checkbox` from Checkbox.tsx with its own name, state and keyboard. The group adds no tab stop.

import { Checkbox } from "./Checkbox";
import { Text } from "tessera";

export type CheckboxListProps = {
  label: string;
  options?: string[];
  // The 1-based row that starts checked, 0 for none. A multi-choice seed is the caller's data, which V1
  // has no list-state update for (#1091); the rows stay uncontrolled after the first build.
  checkedIndex?: int;
  // Reports the row whose box toggled, 0-based.
  onToggle?: (index: int) => void;
  disabled?: boolean;
};

export function CheckboxList({
  label,
  options = [],
  checkedIndex = 0,
  onToggle,
  disabled = false,
}: CheckboxListProps) {
  return (
    <View role="group" aria-label={label} windowing="off" className="tcl">
      {options.map((option, i) => (
        <Checkbox
          key={i}
          label={option}
          defaultChecked={i + 1 === checkedIndex}
          disabled={disabled}
          onToggle={() => onToggle && onToggle(i)}
        >
          <Text>{option}</Text>
        </Checkbox>
      ))}
    </View>
  );
}
