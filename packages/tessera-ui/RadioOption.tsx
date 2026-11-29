// SPDX-License-Identifier: MIT

// `RadioOption`, one choice of `RadioOptions` (issue #1166, ADR-047): the `Radio` look and
// accessibility (Radio.tsx, `radio.css`: `trad`, `trad-dot`, `trad-mark`, `trad-label`) without a
// slot. A component instance with slot children cannot sit in a list template yet (codegen defers
// it), so the group's per-option instance takes a `label` string and reports its `index` through
// `onPick(index: int)` instead of a payload-free `onSelect`. `selected` and `disabled` come from the
// group. Same `radio` semantics as `Radio`: focusable, `aria-checked`, `aria-disabled`; a click and
// Space pick it, and the runtime selects the radio an arrow lands on.

export type RadioOptionProps = {
  label: string;
  selected?: boolean;
  disabled?: boolean;
  index?: int;
  onPick?: (index: int) => void;
};

export function RadioOption({
  label,
  selected = false,
  disabled = false,
  index = 0,
  onPick,
}: RadioOptionProps) {
  return (
    <View
      role="radio"
      tabIndex={0}
      aria-label={label}
      aria-checked={selected ? "true" : "false"}
      aria-disabled={disabled}
      className={`trad ${selected ? "trad-on" : "trad-off"} ${disabled ? "trad-disabled" : "trad-enabled"}`}
      onClick={() => !disabled && onPick(index)}
    >
      <View className="trad-dot">{selected && <View className="trad-mark"></View>}</View>
      <View className="trad-label"><Text>{label}</Text></View>
    </View>
  );
}
