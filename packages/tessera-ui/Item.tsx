// SPDX-License-Identifier: MIT

// `Item`, the tier-5 selectable row of the Instrument library (ADR-064 item 3,
// docs/specs/components/Item.md): one row of a collection — a list row, a selectable option or a
// menu item. It is presentational: `selected` and `disabled` are the caller's values and an
// activation is reported through `onSelect`, so the row holds no state, no press state and no
// copy of the selection. The `item` part (the row box) is the published styling target from
// `item.css`; the label content is a class (`titem-label`) that inherits the row's font and
// colour, so it is not a part of its own. Theme tokens only.
//
// Accessibility: a focusable row named by `label` that reports `aria-disabled`; the role is the
// one `as` selects (`row` is `listitem`, `option` is `option` with `aria-selected`, `menuitem`
// is `menuitem` with no selection attribute; any other value is the `row` form, FR6/AR1). A
// click calls `onSelect` once. Enter and Space activate through the runtime's synthesized
// keyboard click for the `option`/`menuitem` roles (`ClickSynthesizer::keyboard_activatable`),
// which the `onKeyDown` handler suppresses with `preventDefault` in those forms; the `row`
// (`listitem`) form has no synthesized click, so the handler is its one activation path (FR1). A
// key pressed on a control inside the row belongs to that control and does not activate the row.
// A disabled Item never calls `onSelect`.
//
// JSX-subset gaps (section 9 of the spec records each one):
// - `leading` is not a prop. A component has at most one Slot and a second slot prop is
//   `TESSERA_IR_SLOT`, so `children` and `leading` cannot both exist; the leading row and its
//   part are absent.
// - No `usePressFeedback`: the component declares no hook, so pressed is `:active` only and the
//   `ti-pressed` keyboard class of FR8 is a gap (the behaviour needs an owner that attaches it).
// - `onSelect` is an inline handler, so the component lowers through the ordinary path like
//   `Tab`/`Radio`; the bundled `--emit-library-cpp` registry holds only the hook-free `Field`
//   and `Form`.

import { Children, ClickEvent, KeyEvent } from "tessera";

export type ItemProps = {
  label: string;
  as?: string;
  selected?: boolean;
  disabled?: boolean;
  onSelect: () => void;
  children: Children;
};

export function Item({
  label,
  as = "row",
  selected = false,
  disabled = false,
  onSelect,
  children,
}: ItemProps) {
  const role = as === "option" ? "option" : as === "menuitem" ? "menuitem" : "listitem";
  const selectable = as === "option";
  return (
    <View
      part="item"
      role={role}
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      aria-selected={selectable ? (selected ? "true" : "false") : ""}
      className={`titem ${selected ? "ti-selected" : "ti-unselected"} ${disabled ? "ti-disabled" : "ti-enabled"}`}
      onClick={(e: ClickEvent) => {
        disabled && e.stopPropagation();
        !disabled && onSelect();
      }}
      onKeyDown={(e: KeyEvent) => {
        if (
          (e.key === "Enter" || e.key === " ") &&
            e.target === e.currentTarget &&
            role === "listitem"
        ) {
          e.preventDefault();
          !disabled && onSelect();
        }
      }}
    >
      <View className="titem-label">{children}</View>
    </View>
  );
}
