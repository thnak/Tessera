// SPDX-License-Identifier: MIT

// `Select`, the single-choice dropdown of the Instrument library (docs/specs/components/Select.md,
// ADR-081, owner decision of 2026-12-08: a listbox on the overlay host, not a native menu): a
// trigger showing the chosen option and a popup `listbox` of `SelectOption`s (SelectOption.tsx).
// Like `RadioOptions` it is data-driven and owns the selection: `options` is the closed list, the
// value is the 1-based position (an `int`, 0 is none; a string is not a callback payload in V1,
// #1091) and `onChange(value)` reports each change. Uncontrolled by default (`defaultValue`); with
// `controlled` the caller owns it and the Select shows `value`. `disabledOptions` lists the 1-based
// positions that cannot be chosen; `disabled` disables the whole control.
//
// The popup is one declarative `<Overlay>` anchored to the trigger the component owns, non-modal:
// focus moves into it on open (the first enabled option; "focus the chosen option" is not a host mode,
// spec section 9), returns to the trigger on close, and Escape, an outside press and a blur dismiss
// it. The listbox is a `focusGroup="vertical"` with `typeahead`: one tab stop, arrows rove and skip
// disabled options, Home and End jump, a printable key jumps to the next label starting with it.
// Choosing an option sets the value, reports it and closes; choosing the chosen option reports too.
//
// `label` shows above the trigger, as TextField's does; `hideLabel` keeps it as the accessible name
// only, for a toolbar or a caller that draws its own.
//
// Accessibility: the trigger is a `button` named by `label` with `aria-expanded`; its value text is a
// polite live region, so a change is announced without moving focus. Parts: `tsel`, `tsel-trigger`,
// `tsel-value`, `tsel-text`, `tsel-placeholder`, `tsel-chevron`, `tsel-popup` (and `tsel-label`, `tsel-labelled`), from `select.css`.

import { KeyEvent, length, useRef, useState } from "tessera";
import { SelectOption } from "./SelectOption";

export type SelectProps = {
  label: string;
  options?: string[];
  disabledOptions?: int[];
  placeholder?: string;
  defaultValue?: int;
  value?: int;
  controlled?: boolean;
  disabled?: boolean;
  hideLabel?: boolean;
  onChange?: (value: int) => void;
};

export function Select({
  label,
  options = [],
  disabledOptions = [],
  placeholder = "Select",
  defaultValue = 0,
  value = 0,
  controlled = false,
  disabled = false,
  hideLabel = false,
  onChange,
}: SelectProps) {
  const [open, setOpen] = useState<bool>(false);
  const [own, setOwn] = useState<int>(defaultValue);
  const triggerRef = useRef<View>(null);
  const current = controlled ? value : own;
  return (
    <View className={`tsel ${open ? "tsel-open" : "tsel-closed"} ${disabled ? "tsel-disabled" : "tsel-enabled"} ${hideLabel ? "" : "tsel-labelled"}`}>
      {!hideLabel && <Text part="field-label" className="tsel-label">{label}</Text>}
      <View
        ref={triggerRef}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-haspopup="listbox"
        aria-disabled={disabled}
        className="tsel-trigger"
        onClick={() => !disabled && setOpen(!open)}
        onKeyDown={(e: KeyEvent) =>
          (e.key === "ArrowDown" || e.key === "ArrowUp") && !disabled && setOpen(true)}
      >
        <View aria-live="polite" className="tsel-value">
          {current === 0 && <Text className="tsel-placeholder">{placeholder}</Text>}
          {options.map((option, i) => (
            <Text
              key={i}
              className="tsel-text"
              style={{ display: i + 1 === current ? "flex" : "none" }}
            >
              {option}
            </Text>
          ))}
        </View>
        <Text className="tsel-chevron" aria-hidden={true}>v</Text>
      </View>
      <Overlay
        open={open && !disabled}
        anchor={triggerRef}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="listbox"
        onDismiss={() => setOpen(false)}
      >
        <View
          role="listbox"
          aria-label={label}
          focusGroup="vertical"
          typeahead
          className="tsel-popup"
        >
          {options.map((option, i) => (
            <SelectOption
              key={i}
              label={option}
              selected={i + 1 === current}
              disabled={length(disabledOptions.filter((d) => d === i + 1)) > 0}
              onSelect={() => {
                onChange(i + 1);
                setOwn(i + 1);
                setOpen(false);
              }}
            />
          ))}
        </View>
      </Overlay>
    </View>
  );
}
