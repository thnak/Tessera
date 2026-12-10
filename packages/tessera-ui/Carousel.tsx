// SPDX-License-Identifier: MIT

// `Carousel`, a horizontally scrolling rail of items (docs/specs/components/Carousel.md, catalogue
// container.md). It wraps the `Scroll` intrinsic with `axis="x"`, so the engine owns the wheel,
// drag, keyboard and the overlay scrollbar; this adds the stable parts and a named group. The
// navigation buttons and the fade edges of the catalogue are BLOCKED: they need the scroll offset and
// a programmatic scroll from TSX, which V1 does not expose (spec section 9). Parts: `tcar`,
// `tcar-scroll`, `items`, from `carousel.css`.
//
// Accessibility: `group` named by the required `label`; the scroll box is focusable so a keyboard
// can scroll it.

import { Children } from "tessera";

export type CarouselProps = { label: string; children: Children };

export function Carousel({ label, children }: CarouselProps) {
  return (
    <View role="group" aria-label={label} className="tcar">
      <Scroll axis="x" className="tcar-scroll">
        <View part="items" className="tcar-items">{children}</View>
      </Scroll>
    </View>
  );
}
