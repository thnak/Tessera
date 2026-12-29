// SPDX-License-Identifier: MIT

// `Carousel`, a horizontally scrolling rail of items (docs/specs/components/Carousel.md, catalogue
// container.md). It wraps the `Scroll` intrinsic with `axis="x"`, so the engine owns the wheel,
// drag, keyboard and the overlay scrollbar; this adds the stable parts, a named group, the
// catalogue's previous/next navigation buttons, its fade edges and optional page dots. The buttons
// page by one viewport through the ref's `scrollBy` (issue #1617: `scroll-behavior: smooth` eases
// the move, reduced motion jumps); they disable at the edges from the live offset the Scroll's
// `onScroll` reports, and the fade edges fade in exactly where more content waits. The viewport
// width comes from `useElementSize` (the behavior read of the last layout pass), so a press before
// the first scroll still pages by a real width rather than 0. Optional page dots (`pageCount`, 1 to
// 9) are a `PageControl` driven by the page the live offset sits on: the active dot changes only
// when the page index changes, so scrolling within a page causes no re-render, and a dot scrolls
// straight to that page's offset through the ref's `scrollTo`. The component never mirrors the
// scroll offset into a second source of truth. Parts: `tcar`, `tcar-nav-prev`, `tcar-nav-next`,
// `tcar-fade-start`, `tcar-fade-end`, `tcar-rail`, `tcar-scroll`, `tcar-dots`, `items`, from `carousel.css`.
//
// Accessibility: `group` named by the required `label`; the scroll box is focusable so a keyboard
// can scroll it; the nav buttons are `button`s named "Previous"/"Next", disabled at the edges; the
// dots are a `PageControl` group named "<label> pages" whose buttons are named "Page n of count".

import { Children, ScrollEvent, toInt, useElementSize, useRef, useState } from "tessera";
import { PageControl } from "./PageControl";

export type CarouselProps = { label: string; pageCount?: int; children: Children };

export function Carousel({ label, pageCount = 0, children }: CarouselProps) {
  const scrollerRef = useRef<Scroll>(null);
  const viewport = useElementSize(scrollerRef);
  const [atStart, setAtStart] = useState<bool>(true);
  const [atEnd, setAtEnd] = useState<bool>(false);
  const [pageWidth, setPageWidth] = useState<double>(0);
  const [activePage, setActivePage] = useState<int>(1);
  const pages: int = clamp(pageCount, 0, 9);
  const current: int = pages > 0 ? clamp(activePage, 1, pages) : 1;
  const step: double = pageWidth > 0 ? pageWidth : viewport.width;
  return (
    <View role="group" aria-label={label} className="tcar">
      <View className="tcar-rail">
        <View
          role="button"
          tabIndex={0}
          aria-label="Previous"
          aria-disabled={atStart}
          className={`tcar-nav tcar-nav-prev ${atStart ? "tcar-nav-disabled" : ""}`}
          onClick={() => !atStart && scrollerRef.scrollBy(-step, 0)}
        >
          <Text aria-hidden={true}>{"<"}</Text>
        </View>
        <Scroll
          ref={scrollerRef}
          axis="x"
          className="tcar-scroll"
          onScroll={(e: ScrollEvent) => {
            // Guard every setter against the current value: the handler runs on every applied
            // scroll step, and a scroll inside one page or away from an edge must not dirty the
            // component (no re-render per frame). A setter marks the component even when the value is
            // equal, so the guards live here.
            if (e.viewportWidth !== pageWidth) {
              setPageWidth(e.viewportWidth);
            }
            const start: bool = e.offsetX <= 0;
            if (start !== atStart) {
              setAtStart(start);
            }
            const end: bool = e.offsetX + e.viewportWidth >= e.contentWidth - 1;
            if (end !== atEnd) {
              setAtEnd(end);
            }
            if (pages > 0) {
              const width: double = e.viewportWidth > 0 ? e.viewportWidth : step;
              const page: int = width > 0 ? clamp(
                toInt(floor(e.offsetX / width)) + 1,
                1,
                pages
              ) : 1;
              if (page !== activePage) {
                setActivePage(page);
              }
            }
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
          onClick={() => !atEnd && scrollerRef.scrollBy(step, 0)}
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
      {pages > 0 && (
        <View className="tcar-dots">
          <PageControl
            label={`${label} pages`}
            count={pages}
            current={current}
            onSelect={(p: int) => {
              setActivePage(p);
              scrollerRef.scrollTo((p - 1) * step, 0);
            }}
          />
        </View>
      )}
    </View>
  );
}
