// SPDX-License-Identifier: MIT

// `Selector`, the sized single-choice dropdown (docs/specs/components/Selector.md, ADR-064 tier 5): the
// reusable half of `Select`. It composes `Select` (Select.tsx), which owns the trigger, the popup
// `<Overlay>`, the roving `listbox` and the 1-based `int` value (a string is not a callback payload
// in V1, #1091), and adds the one thing Select lacks: a `size` (`sm`, `md`, `lg`) that scales the
// trigger height from the element-size tokens. An unknown size is the `md` look.
//
// Accessibility, keyboard, focus return and dismissal are Select's, unchanged: the trigger is a
// `button` named by `label`, the popup a `listbox`, the chosen value a polite live region.
// Parts: `tsl`, `tsl-sm`, `tsl-md`, `tsl-lg` from `selector.css`, plus Select's `tsel*` from
// `select.css`, which must be registered too. Needs the window's OverlayService.

import { Select } from "./Select";

export type SelectorProps = {
  label: string;
  options?: string[];
  disabledOptions?: int[];
  placeholder?: string;
  defaultValue?: int;
  value?: int;
  controlled?: boolean;
  size?: string;
  disabled?: boolean;
  hideLabel?: boolean;
  onChange?: (value: int) => void;
};

export function Selector({
  label,
  options = [],
  disabledOptions = [],
  placeholder = "Select",
  defaultValue = 0,
  value = 0,
  controlled = false,
  size = "md",
  disabled = false,
  hideLabel = false,
  onChange,
}: SelectorProps) {
  return (
    <View className={`tsl tsl-${size}`}>
      <Select
        label={label}
        options={options}
        disabledOptions={disabledOptions}
        placeholder={placeholder}
        defaultValue={defaultValue}
        value={value}
        controlled={controlled}
        disabled={disabled}
        hideLabel={hideLabel}
        onChange={onChange}
      />
    </View>
  );
}
