// SPDX-License-Identifier: MIT

// `Carousel`, a horizontally scrolling rail of items (docs/specs/components/Carousel.md, catalogue
// container.md). It wraps the `Scroll` intrinsic with `axis="x"`, so the engine owns the wheel,
// drag, keyboard and the overlay scrollbar; this adds the stable parts, a named group, the
// catalogue's previous/next navigation buttons and its fade edges. The buttons page by one
// viewport through the ref's `scrollBy` (issue #1617: `scroll-behavior: smooth` eases the move,
// reduced motion jumps); they disable at the edges from the live offset the Scroll's `onScroll`
// reports, and the fade edges fade in exactly where more content waits. Page dots stay caller
// state (the item count and width are the caller's); the offset is the engine's and is never
// mirrored into a second source of truth. Parts: `tcar`, `tcar-nav-prev`, `tcar-nav-next`,
// `tcar-fade-start`, `tcar-fade-end`, `tcar-scroll`, `items`, from `carousel.css`.
//
// Accessibility: `group` named by the required `label`; the scroll box is focusable so a keyboard
// can scroll it; the nav buttons are `button`s named "Previous"/"Next", disabled at the edges.

import { Children, ScrollEvent, useRef, useState } from "tessera";

export type CarouselProps = { label: string; children: Children };

export function Carousel({ label, children }: CarouselProps) {
  const scrollerRef = useRef<Scroll>(null);
  const [atStart, setAtStart] = useState<bool>(true);
  const [atEnd, setAtEnd] = useState<bool>(false);
  const [page, setPage] = useState<double>(0);
  return (
    <View role="group" aria-label={label} className="tcar">
      <View
        role="button"
        tabIndex={0}
        aria-label="Previous"
        aria-disabled={atStart}
        className={`tcar-nav tcar-nav-prev ${atStart ? "tcar-nav-disabled" : ""}`}
        onClick={() => !atStart && scrollerRef.scrollBy(-page, 0)}
      >
        <Text aria-hidden={true}>{"<"}</Text>
      </View>
      <Scroll
        ref={scrollerRef}
        axis="x"
        className="tcar-scroll"
        onScroll={(e: ScrollEvent) => {
          setPage(e.viewportWidth);
          setAtStart(e.offsetX <= 0);
          setAtEnd(e.offsetX + e.viewportWidth >= e.contentWidth - 1);
        }}
      >
        <View part="items" className="tcar-items">{children}</View>
      </Scroll>
      <View
        role="button"
        tabIndex={0}
        aria-label="Next"
        aria-disabled={atEnd}
        className={`tcar-nav tcar-nav-next ${atEnd ? "tcar-nav-disabled" : ""}`}
        onClick={() => !atEnd && scrollerRef.scrollBy(page, 0)}
      >
        <Text aria-hidden={true}>{">"}</Text>
      </View>
      <View
        aria-hidden={true}
        className={`tcar-fade tcar-fade-start ${atStart ? "tcar-fade-off" : ""}`}
      />
      <View
        aria-hidden={true}
        className={`tcar-fade tcar-fade-end ${atEnd ? "tcar-fade-off" : ""}`}
      />
    </View>
  );
}
