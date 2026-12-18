// SPDX-License-Identifier: MIT

// `MultiSelector`, the multi-choice dropdown (docs/specs/components/MultiSelector.md, ADR-064 tier 5):
// a trigger summarising the chosen options and a popup `listbox` of `MultiSelectorOption`s on the
// overlay host, anchored to the trigger the component owns (ADR-081). It is `Select`'s sibling for
// "any number of these": choosing a row toggles it and the popup stays open, so several can be
// picked in one visit; Escape, an outside press and a blur dismiss it and focus returns to the trigger.
//
// The popup carries an `aria-multiselectable` listbox. An optional search row (`search`) sits
// above the listbox inside the popup panel and filters the options case-insensitively while
// keeping their 1-based positions; ArrowDown in the search moves focus into the listbox. The
// popup has a touch variant (`sheet`, issue #1618): a caller whose layout is touch passes
// `sheet={true}`, and the same listbox mounts in a modal bottom sheet (`<Overlay layer="modal"
// side="bottom">`) with a heading, instead of the anchored non-modal popup. The default stays the
// pointer popup, because the component does not assume the input form of its window (responsive.md);
// a touch page picks `sheet` or drives it from `useBreakpoint()`/`useMediaQuery()`.
//
// The chosen set is a `Set<int>` of 1-based positions, immutable React-style (ADR-111 item 4):
// `setOwn(new Set([...own, p]))` to add, `setOwn(new Set(own.filter(...)))` to remove. The state can
// be built at run time from a list (`new Set(defaultSelection)`), not only from a literal.
// `defaultValue` seeds it once with the listed positions that fall inside `options`; the rest are
// ignored. A string is not a callback payload in V1 (#1091), so `onChange(position)` reports the
// toggled 1-based position and the caller keeps its own copy. With `controlled` the caller owns the
// set through `value` (1-based positions in `options`) and updates it from `onChange(position)`; the
// component does not mutate its own state in that mode. `disabledOptions` lists 1-based positions
// that cannot be toggled; `clearable` shows a trailing button that empties the set and reports
// `onChange(0)`.
//
// The trigger shows `placeholder` while the set is empty and "<n> selected" otherwise, as a polite
// live region so a change is announced without moving focus. Parts: `tms`, `tms-field`,
// `tms-trigger`, `tms-value`, `tms-placeholder`, `tms-chevron`, `tms-clear`, `tms-popup`,
// `tms-popup-list`, `tms-search`, `tms-search-input`, `tms-sheet`, `tms-sheet-heading`,
// `tms-sheet-list` from `multiselector.css`; rows are `MultiSelectorOption`'s. Not built (spec
// section 9): automatic sheet selection (the caller chooses `sheet`; the host does not yet push a
// pointer media query to generated components).

import { KeyEvent, TextChangeEvent, length, useRef, useState } from "tessera";
import { MultiSelectorOption } from "./MultiSelectorOption";

export type MultiSelectorProps = {
  label: string;
  options?: string[];
  defaultValue?: int[];
  value?: int[];
  controlled?: boolean;
  disabledOptions?: int[];
  placeholder?: string;
  clearable?: boolean;
  disabled?: boolean;
  sheet?: boolean;
  search?: boolean;
  onChange?: (position: int) => void;
};

export function MultiSelector({
  label,
  options = [],
  defaultValue = [],
  value = [],
  controlled = false,
  disabledOptions = [],
  placeholder = "Select",
  clearable = false,
  disabled = false,
  sheet = false,
  search = false,
  onChange,
}: MultiSelectorProps) {
  const [open, setOpen] = useState<bool>(false);
  const [own, setOwn] = useState<Set < int>>(
    new Set(defaultValue.filter((p) => p >= 1 && p <= length(options)))
  );
  const [query, setQuery] = useState<string>("");
  const triggerRef = useRef<View>(null);
  const listRef = useRef<View>(null);
  const current = controlled ? value : own;
  const clear = () => {
    if (!controlled) {
      setOwn(new Set());
    }
    onChange(0);
  };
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
            {current.length === 0 && <Text className="tms-placeholder">{placeholder}</Text>}
            {current.length > 0 && <Text className="tms-text">{`${current.length} selected`}</Text>}
          </View>
          <Text className="tms-chevron" aria-hidden={true}>v</Text>
        </View>
        {clearable && current.length > 0 && !disabled && (
          <View
            role="button"
            tabIndex={0}
            aria-label={label + " clear"}
            className="tms-clear"
            onClick={clear}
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
        onDismiss={() => {
          setOpen(false);
          setQuery("");
        }}
      >
        <View className="tms-popup">
          {search && (
            <View className="tms-search">
              <TextInput
                className="tms-search-input"
                aria-label={label + " search"}
                value={query}
                placeholder="Search"
                disabled={disabled}
                aria-disabled={disabled}
                onChange={(e: TextChangeEvent) => setQuery(e.value)}
                onKeyDown={(e: KeyEvent) => e.key === "ArrowDown" && listRef.focus()}
              />
            </View>
          )}
          {search && (
            <View
              ref={listRef}
              role="listbox"
              aria-label={label}
              aria-multiselectable={true}
              focusGroup="vertical"
              typeahead
              tabIndex={-1}
              className="tms-popup-list"
            >
              {options.map((option, i) => (
                <MultiSelectorOption
                  key={i}
                  label={option}
                  selected={current.has(i + 1)}
                  disabled={length(disabledOptions.filter((d) => d === i + 1)) > 0}
                  hidden={!option.toLowerCase().includes(query.toLowerCase())}
                  onToggle={() => {
                    if (!controlled) {
                      if (current.has(i + 1)) {
                        setOwn(new Set(current.filter((v) => v !== i + 1)));
                      } else {
                        setOwn(new Set([...current, i + 1]));
                      }
                    }
                    onChange(i + 1);
                  }}
                />
              ))}
            </View>
          )}
          {!search && (
            <View
              role="listbox"
              aria-label={label}
              aria-multiselectable={true}
              focusGroup="vertical"
              typeahead
              className="tms-popup-list"
            >
              {options.map((option, i) => (
                <MultiSelectorOption
                  key={i}
                  label={option}
                  selected={current.has(i + 1)}
                  disabled={length(disabledOptions.filter((d) => d === i + 1)) > 0}
                  onToggle={() => {
                    if (!controlled) {
                      if (current.has(i + 1)) {
                        setOwn(new Set(current.filter((v) => v !== i + 1)));
                      } else {
                        setOwn(new Set([...current, i + 1]));
                      }
                    }
                    onChange(i + 1);
                  }}
                />
              ))}
            </View>
          )}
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
        onDismiss={() => {
          setOpen(false);
          setQuery("");
        }}
      >
        <View role="region" aria-label={label} className="tms-sheet">
          <View role="heading" aria-level={2} className="tms-sheet-heading">
            <Text>{label}</Text>
          </View>
          {search && (
            <View className="tms-search">
              <TextInput
                className="tms-search-input"
                aria-label={label + " search"}
                value={query}
                placeholder="Search"
                disabled={disabled}
                aria-disabled={disabled}
                onChange={(e: TextChangeEvent) => setQuery(e.value)}
              />
            </View>
          )}
          <View
            role="listbox"
            aria-label={label}
            aria-multiselectable={true}
            focusGroup="vertical"
            typeahead
            className="tms-sheet-list"
          >
            {options.map((option, i) => (
              <MultiSelectorOption
                key={i}
                label={option}
                selected={current.has(i + 1)}
                disabled={length(disabledOptions.filter((d) => d === i + 1)) > 0}
                hidden={search && !option.toLowerCase().includes(query.toLowerCase())}
                onToggle={() => {
                  if (!controlled) {
                    if (current.has(i + 1)) {
                      setOwn(new Set(current.filter((v) => v !== i + 1)));
                    } else {
                      setOwn(new Set([...current, i + 1]));
                    }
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
