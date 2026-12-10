// SPDX-License-Identifier: MIT

// `TopNavFlex`, the flexible area of a `TopNav` (TopNav.tsx): an empty box that grows to take the free
// width of the bar, so the children after it sit at the far end. It is decorative and takes no focus.
// Part: `ttn-flex`, from `top-nav.css`.

export function TopNavFlex() {
  return <View aria-hidden={true} className="ttn-flex" />;
}
