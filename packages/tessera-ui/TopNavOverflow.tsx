// SPDX-License-Identifier: MIT
// `TopNavOverflow`, the caller-composed automatic "More" menu of the top navigation bar
// (issue #1654, TopNav.md section 9). `TopNav` itself stays stateless and slot-based: it cannot
// move slot children into a second container, so the overflow composition lives here, exactly as
// the spec deferred it. The composition owns the row the `useOverflow` behavior measures
// (docs/specs/use-overflow-v1.md): leading items render as `TopNavItem`s, the rest collapse into
// a `Menu` named by `moreLabel` holding one `MenuItem` per hidden destination, and selecting a
// hidden destination selects exactly like the visible item would.
//
// Destinations are parallel arrays (the subset has no record-array prop, cf. ScrollSpy.tsx):
// labels/values/disabled by index. Indices are a fixed state list (the AgendaRow precedent);
// rendering more than 32 destinations needs a longer list.
//
// Selection is internal state, because a callback prop takes no `string` parameter
// (component-model-v1 section 3): picking a destination moves `selected` inside the
// composition and calls the payload-free `onSelect` once, so the caller re-reads its props.
// The caller may also drive `selectedIndex` itself; the prop wins while it names a destination.
//
// Cut rule: `count` from `useOverflow`. The More trigger is a flex sibling OUTSIDE the measured
// row (the OverflowList shape), so flex already excludes its width and no reservation is needed:
// the row's own content width is what the items may use, with `gap` (the bar's `--space-1`)
// between them. Before the first layout the behavior reports the narrow frame (count 0,
// overflowing), and the composition renders every item until it reports `overflowing`, so the
// first real layout measures the full set and the cut settles within a frame or two.
//
// Accessibility: the bar is a `navigation` landmark (TopNav); visible items are buttons with
// `aria-current`; the More trigger is a `button` with `aria-haspopup="menu"`; a hidden
// destination stays reachable through the menu. Parts: `ttno-items`, `ttno-more`, from
// `top-nav-overflow.css`.

import { useOverflow, useRef, useState } from "tessera";
import { Menu } from "./Menu";
import { MenuItem } from "./MenuItem";
import { TopNav } from "./TopNav";
import { TopNavItem } from "./TopNavItem";

export type TopNavOverflowProps = {
  label: string;
  productName?: string;
  productIcon?: string;
  onProduct?: () => void;
  moreLabel?: string;
  // The bar's horizontal item gap in px (top-nav.css `--space-1`).
  gap?: int;
  // Controlled selection: 9999 (the default, since a negative literal is not a legal prop
  // default in the subset) means the composition owns the selection.
  selectedIndex?: int;
  itemLabels: string[];
  itemValues: string[];
  itemDisabled: bool[];
  // Payload-free, called once per pick (component-model-v1 section 3).
  onSelect?: () => void;
};

export function TopNavOverflow({
  label,
  productName = "",
  productIcon = "",
  onProduct,
  moreLabel = "More",
  gap = 4,
  selectedIndex = 9999,
  itemLabels,
  itemValues,
  itemDisabled,
  onSelect,
}: TopNavOverflowProps) {
  const row = useRef<View>(null);
  const overflow = useOverflow(row, { gap: gap });
  const [picked, setPicked] = useState<int>(0);
  const [rows, setRows] = useState<int[]>([
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25,
    26, 27, 28, 29, 30, 31,
  ]);
  const total = itemLabels.length;
  const current = selectedIndex < 9999 && selectedIndex < total ? selectedIndex : picked;
  const hidden = overflow.overflowing ? total - overflow.count : 0;
  const visible = rows.filter(
    (index) => index < total && (!overflow.overflowing || index < overflow.count)
  );
  const rest = rows.filter(
    (index) => index < total && overflow.overflowing && index >= overflow.count
  );
  return (
    <TopNav label={label} productName={productName} productIcon={productIcon} onProduct={onProduct}>
      <View ref={row} className="ttno-items">
        {visible.map((index) => (
          <TopNavItem
            key={itemValues[index]}
            label={itemLabels[index]}
            selected={index === current}
            disabled={itemDisabled[index]}
            onSelect={() => {
              setPicked(index);
              onSelect && onSelect();
            }}
          />
        ))}
      </View>
      <View
        className="ttno-more"
        style={{ display: overflow.overflowing && hidden > 0 ? "flex" : "none" }}
      >
        <Menu label={moreLabel} align="end">
          {rest.map((index) => (
            <MenuItem
              key={itemValues[index]}
              label={itemLabels[index]}
              disabled={itemDisabled[index]}
              onSelect={() => {
                setPicked(index);
                onSelect && onSelect();
              }}
            />
          ))}
        </Menu>
      </View>
    </TopNav>
  );
}
