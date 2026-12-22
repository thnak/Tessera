// SPDX-License-Identifier: MIT

// `ScrollSpy`, the caller-composed scroll-spy of the navigation family (issue #1653,
// docs/specs/components/TopNav.md section 9 and Outline.md section 9): a vertical `Scroll`
// whose sections the caller declares by their content offsets, deriving the active section
// from the live `ScrollEvent` offset the engine reports (issue #1617). The nav marks
// `active`/`selected` from the same state, and selecting an item scrolls to the section's
// declared offset through the scroll box ref's `scrollTo()` (issue #1617). No engine
// primitive and no library hook: this is the page composition the TopNav/Outline specs
// deferred to the caller, written once so a page does not re-derive the threshold rule per
// section. The nav is one `OutlineItem` per entry of `sectionIds` (the list loop, so any
// number of sections), and the state holds only the active id, so a scroll event that does
// not change the section causes no re-render.
//
// The rule: the active section is the last one whose top is at or above the viewport's top
// edge plus `lead` px (the sticky bar height a page reads under), and the final section takes
// over when the scroll reaches the content end, so a short last section still activates.
// Sections are declared in document order; callers keep the offsets matching the laid-out
// heading positions (layout owns the truth, this composition only reads the scroll offset).
//
// `ScrollSpy` owns the scroll box; the page composes the nav beside it. Parts: `tspy`,
// `tspy-view`, `tspy-nav`, `tspy-content`, from `scroll-spy.css`.
//
// Accessibility: the scroll box is focusable (the engine's keyboard scroll); the nav keeps
// its own landmark and `aria-current` from `Outline`/`TopNavItem`, driven by the active id.

import { Children, ScrollEvent, length, useRef, useState } from "tessera";
import { Outline } from "./Outline";
import { OutlineItem } from "./OutlineItem";

export type ScrollSpyProps = {
  label: string;
  // The sections in document order as parallel arrays (the subset has no record-array prop).
  sectionIds: string[];
  sectionLabels: string[];
  sectionTops: double[];
  // px below the viewport top a section counts as reached (the sticky bar height); 0 reads
  // the exact top edge.
  lead?: double;
  children: Children;
};

export function ScrollSpy({
  label,
  sectionIds,
  sectionLabels,
  sectionTops,
  lead = 0,
  children,
}: ScrollSpyProps) {
  const scrollerRef = useRef<Scroll>(null);
  const [active, setActive] = useState<string>(
    length(sectionTops) > 0 && sectionTops[0] <= lead ? sectionIds[0] : ""
  );
  const spy = (e: ScrollEvent) => {
    const atEnd = e.offsetY + e.viewportHeight >= e.contentHeight - 1;
    const reached = sectionTops.slice(0, length(sectionIds)).filter((top) =>
      atEnd || e.offsetY + lead >= top);
    const current = reached.length > 0 ? sectionIds[reached.length - 1] : "";
    if (current !== active) {
      setActive(current);
    }
  };
  return (
    <View role="group" aria-label={label} className="tspy">
      <View className="tspy-nav">
        <Outline label={label}>
          {sectionIds.map((id, index) => (
            <OutlineItem
              key={id}
              label={sectionLabels[index]}
              active={active === id}
              onSelect={() => {
                setActive(id);
                scrollerRef.scrollTo(0, sectionTops[index]);
              }}
            />
          ))}
        </Outline>
      </View>
      <Scroll ref={scrollerRef} axis="y" className="tspy-view" onScroll={spy}>
        <View className="tspy-content">{children}</View>
      </Scroll>
    </View>
  );
}
