// SPDX-License-Identifier: MIT

// `Item`, the tier-5 selectable row of the Instrument library (ADR-064 item 3,
// docs/specs/components/Item.md): one row of a collection — a list row, a selectable option or a
// menu item. It is presentational: `selected` and `disabled` are the caller's values and an
// activation is reported through `onSelect`, so the row holds no state, no press state and no
// copy of the selection. The `item` part (the row box) is the published styling target from
// `item.css`; the label content is a class (`titem-label`) that inherits the row's font and
// colour, so it is not a part of its own. Theme tokens only.
//
// Accessibility: a focusable `listitem` named by `label` that reports `aria-disabled`. A click,
// Enter or Space call `onSelect` once; a disabled Item never calls it. `role="listitem"` is not
// in `ClickSynthesizer::keyboard_activatable`, so the runtime synthesizes no keyboard click and
// the Item's own `onKeyDown` is the one activation path (FR1). The row form carries no
// `aria-selected` (ARIA forbids it on a `listitem`): selection is the `ti-selected` class and the
// accent leading edge, as on `ListItem`.
//
// JSX-subset gaps (section 9 of the spec records each one):
// - `as` is not a prop. `role` is a literal-only attribute, so a component cannot forward a prop
//   into it, and one root / one Slot rules out branching on `as` with a literal role per branch.
//   This file is the default `row` (`listitem`) form; the `option` and `menuitem` roles wait for
//   a role expression or named slots.
// - `leading` is not a prop. A component has at most one Slot and a second slot prop is
//   `TESSERA_IR_SLOT`, so `children` and `leading` cannot both exist; the leading row and its
//   part are absent.
// - `selected` is visual only in this form: `aria-selected` does not belong on a `listitem`.
// - No `usePressFeedback`: the component declares no hook, so pressed is `:active` only and the
//   `ti-pressed` keyboard class of FR8 is a gap (the behaviour needs an owner that attaches it).
// - `onSelect` is an inline handler, so the component lowers through the ordinary path like
//   `Tab`/`Radio`; the bundled `--emit-library-cpp` registry holds only the hook-free `Field`
//   and `Form`.

import { Children, KeyEvent } from "tessera";

export type ItemProps = {
  label: string;
  selected?: boolean;
  disabled?: boolean;
  onSelect: () => void;
  children: Children;
};

export function Item({ label, selected = false, disabled = false, onSelect, children }: ItemProps) {
  return (
    <View
      part="item"
      role="listitem"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      className={`titem ${selected ? "ti-selected" : "ti-unselected"} ${disabled ? "ti-disabled" : "ti-enabled"}`}
      onClick={() => !disabled && onSelect()}
      onKeyDown={(e: KeyEvent) => (e.key === "Enter" || e.key === " ") && !disabled && onSelect()}
    >
      <View className="titem-label">{children}</View>
    </View>
  );
}
