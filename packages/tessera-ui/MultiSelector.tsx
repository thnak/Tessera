// SPDX-License-Identifier: MIT

// `MultiSelector`, the multi-choice dropdown (docs/specs/components/MultiSelector.md, ADR-064 tier 5):
// a trigger summarising the chosen options and a popup `listbox` of `MultiSelectorOption`s on the
// overlay host, anchored to the trigger the component owns (ADR-081). It is `Select`'s sibling for
// "any number of these": choosing a row toggles it and the popup stays open, so several can be
// picked in one visit; Escape, an outside press and a blur dismiss it and focus returns to the trigger.
//
// The popup has a touch variant (`sheet`, issue #1618): a caller whose layout is touch passes
// `sheet={true}`, and the same listbox mounts in a modal bottom sheet (`<Overlay layer="modal"
// side="bottom">`) with a heading, instead of the anchored non-modal popup. The default stays the
// pointer popup, because the component does not assume the input form of its window (responsive.md);
// a touch page picks `sheet` or drives it from `useBreakpoint()`/`useMediaQuery()`.
//
// The chosen set is a `Set<int>` of 1-based positions, immutable React-style (ADR-111 item 4):
// `setSel(new Set([...sel, p]))` to add, `setSel(new Set(sel.filter(...)))` to remove. The state can
// be built at run time from a list (`new Set(defaultSelection)`), not only from a literal.
// `defaultValue` seeds it once with the listed positions that fall inside `options`; the rest are
// ignored. A string is not a callback payload in V1 (#1091), so `onChange(position)` reports the
// toggled 1-based position and the caller keeps its own copy. `disabledOptions` lists 1-based
// positions that cannot be toggled; `clearable` shows a trailing button that empties the set and
// reports `onChange(0)`.
//
// The trigger shows `placeholder` while the set is empty and "<n> selected" otherwise, as a polite
// live region so a change is announced without moving focus. Parts: `tms`, `tms-field`,
// `tms-trigger`, `tms-value`, `tms-placeholder`, `tms-chevron`, `tms-clear`, `tms-popup`,
// `tms-sheet`, `tms-sheet-heading`, `tms-sheet-list` from `multiselector.css`; rows are
// `MultiSelectorOption`'s. Not built (spec section 9): the in-popup search row, a controlled value
// and automatic sheet selection (`sheet` is chosen by the caller).

import { KeyEvent, length, useRef, useState } from "tessera";
import { MultiSelectorOption } from "./MultiSelectorOption";

export type MultiSelectorProps = {
  label: string;
  options?: string[];
  defaultValue?: int[];
  disabledOptions?: int[];
  placeholder?: string;
  clearable?: boolean;
  disabled?: boolean;
  sheet?: boolean;
  onChange?: (position: int) => void;
};

export function MultiSelector({
  label,
  options = [],
  defaultValue = [],
  disabledOptions = [],
  placeholder = "Select",
  clearable = false,
  disabled = false,
  sheet = false,
  onChange,
}: MultiSelectorProps) {
  const [open, setOpen] = useState<bool>(false);
  const [sel, setSel] = useState<Set < int>>(
    new Set(defaultValue.filter((p) => p >= 1 && p <= length(options)))
  );
  const triggerRef = useRef<View>(null);
  return (
    <View className={`tms ${open ? "tms-open" : "tms-closed"} ${disabled ? "tms-disabled" : "tms-enabled"}`}>
      <View className="tms-field">
        <View
          ref={triggerRef}
          role="button"
          tabIndex={0}
          aria-label={label}
          aria-expanded={open ? "true" : "false"}
          aria-haspopup={sheet ? "dialog" : "listbox"}
          aria-disabled={disabled}
          className="tms-trigger"
          onClick={() => !disabled && setOpen(!open)}
          onKeyDown={(e: KeyEvent) =>
            (e.key === "ArrowDown" || e.key === "ArrowUp") && !disabled && setOpen(true)}
        >
          <View aria-live="polite" className="tms-value">
            {sel.length === 0 && <Text className="tms-placeholder">{placeholder}</Text>}
            {sel.length > 0 && <Text className="tms-text">{`${sel.length} selected`}</Text>}
          </View>
          <Text className="tms-chevron" aria-hidden={true}>v</Text>
        </View>
        {clearable && sel.length > 0 && !disabled && (
          <View
            role="button"
            tabIndex={0}
            aria-label={label + " clear"}
            className="tms-clear"
            onClick={() => {
              setSel(new Set());
              onChange(0);
            }}
          >
            <Text aria-hidden={true}>x</Text>
          </View>
        )}
      </View>
      <Overlay
        open={open && !disabled && !sheet}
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
          className="tms-popup"
        >
          {options.map((option, i) => (
            <MultiSelectorOption
              key={i}
              label={option}
              selected={sel.has(i + 1)}
              disabled={length(disabledOptions.filter((d) => d === i + 1)) > 0}
              onToggle={() => {
                if (sel.has(i + 1)) {
                  setSel(new Set(sel.filter((v) => v !== i + 1)));
                } else {
                  setSel(new Set([...sel, i + 1]));
                }
                onChange(i + 1);
              }}
            />
          ))}
        </View>
      </Overlay>
      <Overlay
        open={open && !disabled && sheet}
        layer="modal"
        side="bottom"
        align="center"
        focus="content"
        dismissOnOutside={true}
        id="sheet"
        onDismiss={() => setOpen(false)}
      >
        <View role="region" aria-label={label} className="tms-sheet">
          <View role="heading" aria-level={2} className="tms-sheet-heading">
            <Text>{label}</Text>
          </View>
          <View
            role="listbox"
            aria-label={label}
            focusGroup="vertical"
            typeahead
            className="tms-sheet-list"
          >
            {options.map((option, i) => (
              <MultiSelectorOption
                key={i}
                label={option}
                selected={sel.has(i + 1)}
                disabled={length(disabledOptions.filter((d) => d === i + 1)) > 0}
                onToggle={() => {
                  if (sel.has(i + 1)) {
                    setSel(new Set(sel.filter((v) => v !== i + 1)));
                  } else {
                    setSel(new Set([...sel, i + 1]));
                  }
                  onChange(i + 1);
                }}
              />
            ))}
          </View>
        </View>
      </Overlay>
    </View>
  );
}
