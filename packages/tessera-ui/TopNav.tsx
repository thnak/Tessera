// SPDX-License-Identifier: MIT

// `TopNav`, the horizontal navigation bar of the Instrument library (ADR-064 item 3, family
// Navigation, docs/specs/components/TopNav.md): the product (an optional icon and name that act as
// the home link), then the destinations: `TopNavItem`s (TopNavItem.tsx), a `TopNavFlex`
// (TopNavFlex.tsx) that takes the free width, and trailing controls. Parts: `ttn`, `ttn-product`,
// `ttn-product-icon`, `ttn-product-name`, `ttn-items` and `ttn-measure`, from `top-nav.css`.
//
// More menu (issue #1654): a component has one Slot and cannot move slot children into a second
// container, so the bar cannot overflow its `children` by itself (spec section 9). The automatic
// path is therefore data-driven, like `Select`'s `options`: pass `items` (the labels, in order) and
// `onSelect(index)` (the 1-based position), and the bar measures the items row with `useOverflow`
// (docs/specs/use-overflow-v1.md). Every item is rendered in the row (the measurement needs all
// widths, as `OverflowList` does); the ones past the cut carry `hidden` (`visibility: hidden` on
// the item, so they keep their box for the walk but leave paint, hit testing, focus and the
// accessibility tree) and appear instead as `MenuItem`s
// in the bar's own "More" `Menu` (Menu.tsx, `align="end"`, so the popup lines up with the end edge
// of the trigger in LTR and RTL alike). The boundary is pinned: an item fits when its width, plus
// the gaps before it, fits the row width minus `moreReserved` (the More trigger width); at exactly
// that width it still fits, one pixel narrower it moves to the menu. Before the first layout
// nothing is measured (`count` 0 with `overflowing` true, use-overflow rule 6), so the bar shows
// the More trigger alone for one frame and settles in one pass. The `children` form keeps working
// untouched: a caller who composes `TopNavItem`s (and, if wanted, a trailing `Menu` named "More"
// holding the rest) gets the classic bar, and `items` is only consulted when it is non-empty. The
// caller keeps the selected item either way: `selectedItem` (1-based, 0 is none) marks the inline
// item and, when the selected destination sits in the menu, the trigger reads
// "<moreLabel>: <its label>" so the current page is never invisible.
//
// Accessibility: `role="navigation"` named by the required `label`. The product is a focusable
// `button` named by `productName` (or `label` when the name is empty); the items are Tab stops in
// order. The More trigger is Menu's `button` with `aria-expanded`; the popup is a `menu` whose items
// rove with the arrows, wrap, typeahead, and dismiss on Escape with focus back on the trigger.

import { Children, length, toInt, useOverflow, useRef } from "tessera";
import { Icon } from "./Icon";
import { Menu } from "./Menu";
import { MenuItem } from "./MenuItem";
import { TopNavItem } from "./TopNavItem";

export type TopNavProps = {
  label: string;
  productName?: string;
  productIcon?: string;
  onProduct?: () => void;
  items?: string[];
  selectedItem?: int;
  moreLabel?: string;
  moreReserved?: int;
  moreGap?: int;
  onSelect?: (index: int) => void;
  children: Children;
};

export function TopNav({
  label,
  productName = "",
  productIcon = "",
  onProduct,
  items = [],
  selectedItem = 0,
  moreLabel = "More",
  moreReserved = 72,
  moreGap = 4,
  onSelect,
  children,
}: TopNavProps) {
  const row = useRef<View>(null);
  const overflow = useOverflow(row, { reserved: moreReserved, gap: moreGap });
  const shown = items.length > 0;
  const cut = shown ? clamp(toInt(overflow.count), 0, length(items)) : 0;
  const hidden = shown ? length(items) - cut : 0;
  const selectedLabel = selectedItem > cut &&
    selectedItem <= length(items) ? items[selectedItem - 1] : "";
  const moreName = selectedLabel !== "" ? `${moreLabel}: ${selectedLabel}` : moreLabel;
  return (
    <View role="navigation" aria-label={label} className="ttn">
      {(productName !== "" || productIcon !== "") && (
        <View
          role="button"
          tabIndex={0}
          aria-label={productName !== "" ? productName : label}
          className="ttn-product"
          onClick={() => onProduct && onProduct()}
        >
          {productIcon !== "" && (
            <View className="ttn-product-icon"><Icon name={productIcon} /></View>
          )}
          {productName !== "" && <Text className="ttn-product-name">{productName}</Text>}
        </View>
      )}
      {!shown && <View className="ttn-items">{children}</View>}
      {shown && (
        <View className="ttn-items">
          <View ref={row} windowing="off" className="ttn-measure">
            {items.map((name, i) => (
              <TopNavItem
                key={i}
                label={name}
                hidden={i + 1 > cut}
                selected={i + 1 === selectedItem}
                onSelect={() => onSelect && onSelect(i + 1)}
              />
            ))}
          </View>
          {(overflow.overflowing || hidden > 0) && (
            <Menu label={moreName} align="end">
              <View windowing="off" className="ttn-more">
                {items.slice(cut, length(items)).map((name, i) => (
                  <MenuItem
                    key={i}
                    label={name}
                    onSelect={() => onSelect && onSelect(cut + i + 1)}
                  />
                ))}
              </View>
            </Menu>
          )}
        </View>
      )}
    </View>
  );
}
