// SPDX-License-Identifier: MIT

// `ComplexSelector`, the single-choice dropdown whose options carry a description line
// (docs/specs/components/Selector.md, ADR-064 tier 5): "Plan: Pro - for teams", "Role: Editor - can
// change content". It is `Select`'s shape (Select.tsx) with a record option instead of a string:
// `options` is a list of `ComplexOptionRec` (`label` and `description`, a typed record prop, ADR-103), the value is
// the 1-based position (an `int`, 0 is none; a string is not a callback payload in V1, #1091) and
// `onChange(value)` reports each change. Uncontrolled by default (`defaultValue`); with `controlled`
// the caller owns it. `disabledOptions` lists 1-based positions that cannot be chosen.
//
// The trigger shows the chosen row's label and description; the popup is one declarative
// `<Overlay>` (ADR-081) anchored to the trigger, non-modal, with a roving `listbox` of
// `ComplexSelectorOption`s: focus moves in on open, returns to the trigger on close, and Escape, an
// outside press and a blur dismiss it. Choosing the chosen row reports too, as Select does.
//
// Accessibility: the trigger is a `button` named by `label` with `aria-expanded`, its value text a
// polite live region. Parts: `tcs`, `tcs-trigger`, `tcs-value`, `tcs-text`, `tcs-desc`,
// `tcs-placeholder`, `tcs-chevron`, `tcs-popup` from `complexselector.css`.

import { KeyEvent, length, useRef, useState } from "tessera";
import { ComplexSelectorOption } from "./ComplexSelectorOption";

export type ComplexOptionRec = { label: string; description: string };

export type ComplexSelectorProps = {
  label: string;
  options?: ComplexOptionRec[];
  disabledOptions?: int[];
  placeholder?: string;
  defaultValue?: int;
  value?: int;
  controlled?: boolean;
  disabled?: boolean;
  onChange?: (value: int) => void;
};

export function ComplexSelector({
  label,
  options = [],
  disabledOptions = [],
  placeholder = "Select",
  defaultValue = 0,
  value = 0,
  controlled = false,
  disabled = false,
  onChange,
}: ComplexSelectorProps) {
  const [open, setOpen] = useState<bool>(false);
  const [own, setOwn] = useState<int>(defaultValue);
  const triggerRef = useRef<View>(null);
  const current = controlled ? value : own;
  return (
    <View className={`tcs ${open ? "tcs-open" : "tcs-closed"} ${disabled ? "tcs-disabled" : "tcs-enabled"}`}>
      <View
        ref={triggerRef}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-haspopup="listbox"
        aria-disabled={disabled}
        className="tcs-trigger"
        onClick={() => !disabled && setOpen(!open)}
        onKeyDown={(e: KeyEvent) =>
          (e.key === "ArrowDown" || e.key === "ArrowUp") && !disabled && setOpen(true)}
      >
        <View aria-live="polite" className="tcs-value">
          {current === 0 && <Text className="tcs-placeholder">{placeholder}</Text>}
          {options.map((option, i) => (
            <View
              key={i}
              className="tcs-text"
              style={{ display: i + 1 === current ? "flex" : "none" }}
            >
              <Text>{option.label}</Text>
              {option.description !== "" && <Text className="tcs-desc">{option.description}</Text>}
            </View>
          ))}
        </View>
        <Text className="tcs-chevron" aria-hidden={true}>v</Text>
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
          className="tcs-popup"
        >
          {options.map((option, i) => (
            <ComplexSelectorOption
              key={i}
              label={option.label}
              description={option.description}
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
