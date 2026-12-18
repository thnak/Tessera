// SPDX-License-Identifier: MIT

// `TransferListSelector`, a field whose value is picked in a dual list (docs/specs/components/
// TransferListSelector.md, ADR-064 tier 5): a label, an optional description, a trigger that shows how
// many items are applied, and a popup holding a `TransferList` (TransferList.tsx) with its Apply and
// Cancel footer. It is `MultiSelector`'s answer for lists too long for a checkbox popup.
//
// The popup is one declarative `<Overlay>` (ADR-081) anchored to the trigger the component owns. Its
// child is the author's own subtree, so the TransferList keeps its draft and its applied set across
// closes. Apply commits the draft, reports `onApply(count)` and closes; Cancel restores the last
// applied set and closes. Escape, an outside press and a blur only close: the draft is kept for the
// next open, as a closed popup does not discard typing. The applied set is not a callback payload (a
// string or list is not one in V1, #1091); the caller learns the count and the positions that moved
// (`onChange(position)`, 0 for a bulk move) and keeps its own copy.
//
// A touch layout passes `sheet={true}` (issue #1618) for the modal bottom-sheet variant: the same
// TransferList, draft and Apply/Cancel mount in `<Overlay layer="modal" side="bottom">` under a
// heading. The default stays the pointer popup; the caller chooses the variant from its layout.
//
// Accessibility: the trigger is a `button` named by `label` with `aria-expanded`; its summary text,
// "<n> selected" or `placeholder`, is a polite live region. Parts: `ttls`, `ttls-label`,
// `ttls-desc`, `ttls-trigger`, `ttls-value`, `ttls-chevron`, `ttls-popup`, `ttls-sheet`,
// `ttls-sheet-heading`, `ttls-sheet-body` from `transferlistselector.css`; the popup body uses
// `transferlist.css`, which must be registered too.

import { KeyEvent, length, useRef, useState } from "tessera";
import { TransferList } from "./TransferList";

export type TransferListSelectorProps = {
  label: string;
  items?: string[];
  defaultValue?: string[];
  description?: string;
  placeholder?: string;
  availableLabel?: string;
  selectedLabel?: string;
  applyLabel?: string;
  cancelLabel?: string;
  disabled?: boolean;
  sheet?: boolean;
  onChange?: (position: int) => void;
  onApply?: (count: int) => void;
};

export function TransferListSelector({
  label,
  items = [],
  defaultValue = [],
  description = "",
  placeholder = "Select",
  availableLabel = "Available",
  selectedLabel = "Selected",
  applyLabel = "Apply",
  cancelLabel = "Cancel",
  disabled = false,
  sheet = false,
  onChange,
  onApply,
}: TransferListSelectorProps) {
  const [open, setOpen] = useState<bool>(false);
  const [count, setCount] = useState<int>(length(new Set(defaultValue)));
  const triggerRef = useRef<View>(null);
  return (
    <View className={`ttls ${open ? "ttls-open" : "ttls-closed"} ${disabled ? "ttls-disabled" : "ttls-enabled"}`}>
      <Text part="field-label" className="ttls-label">{label}</Text>
      {description !== "" && <Text className="ttls-desc">{description}</Text>}
      <View
        ref={triggerRef}
        role="button"
        tabIndex={0}
        aria-label={label}
        aria-expanded={open ? "true" : "false"}
        aria-haspopup="dialog"
        aria-disabled={disabled}
        className="ttls-trigger"
        onClick={() => !disabled && setOpen(!open)}
        onKeyDown={(e: KeyEvent) =>
          (e.key === "ArrowDown" || e.key === "ArrowUp") && !disabled && setOpen(true)}
      >
        <View aria-live="polite" className="ttls-value">
          {count === 0 && <Text className="ttls-placeholder">{placeholder}</Text>}
          {count > 0 && <Text>{`${count} selected`}</Text>}
        </View>
        <Text className="ttls-chevron" aria-hidden={true}>v</Text>
      </View>
      <Overlay
        open={open && !disabled && !sheet}
        anchor={triggerRef}
        layer="overlay"
        side="bottom"
        align="start"
        gap={4}
        focus="content"
        id="transfer"
        onDismiss={() => setOpen(false)}
      >
        <View className="ttls-popup">
          <TransferList
            label={label}
            items={items}
            defaultValue={defaultValue}
            availableLabel={availableLabel}
            selectedLabel={selectedLabel}
            applyLabel={applyLabel}
            cancelLabel={cancelLabel}
            footer
            onChange={onChange}
            onApply={(n: int) => {
              setCount(n);
              onApply(n);
              setOpen(false);
            }}
            onCancel={() => setOpen(false)}
          />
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
        <View role="region" aria-label={label} className="ttls-sheet">
          <View role="heading" aria-level={2} className="ttls-sheet-heading">
            <Text>{label}</Text>
          </View>
          <View className="ttls-sheet-body">
            <TransferList
              label={label}
              items={items}
              defaultValue={defaultValue}
              availableLabel={availableLabel}
              selectedLabel={selectedLabel}
              applyLabel={applyLabel}
              cancelLabel={cancelLabel}
              footer
              onChange={onChange}
              onApply={(n: int) => {
                setCount(n);
                onApply(n);
                setOpen(false);
              }}
              onCancel={() => setOpen(false)}
            />
          </View>
        </View>
      </Overlay>
    </View>
  );
}
