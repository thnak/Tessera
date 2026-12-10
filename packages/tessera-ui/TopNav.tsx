// SPDX-License-Identifier: MIT

// `TopNav`, the horizontal navigation bar of the Instrument library (ADR-064 item 3, family
// Navigation, docs/specs/components/TopNav.md): the product (an optional icon and name that act as
// the home link), then the destinations in the Children slot: `TopNavItem`s (TopNavItem.tsx), a
// `TopNavFlex` (TopNavFlex.tsx) that takes the free width, and trailing controls. It owns no state:
// the caller keeps the selected item. Parts: `ttn`, `ttn-product`, `ttn-product-icon`,
// `ttn-product-name` and `ttn-items`, from `top-nav.css`.
//
// More menu: a component has one Slot and cannot move slot children into a second container, so the
// bar cannot move the items that do not fit into a "More" menu by itself (spec section 9). The
// caller composes it: the last child is a `Menu` named "More" holding the rest, and
// `useOverflow` on a wrapping page decides how many items to show.
//
// Accessibility: `role="navigation"` named by the required `label`. The product is a focusable
// `button` named by `productName` (or `label` when the name is empty); the items are Tab stops in
// order.

import { Children } from "tessera";
import { Icon } from "./Icon";

export type TopNavProps = {
  label: string;
  productName?: string;
  productIcon?: string;
  onProduct?: () => void;
  children: Children;
};

export function TopNav({
  label,
  productName = "",
  productIcon = "",
  onProduct,
  children,
}: TopNavProps) {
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
      <View className="ttn-items">{children}</View>
    </View>
  );
}
