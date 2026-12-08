// SPDX-License-Identifier: MIT

// `Pagination`, the page switcher of the Instrument library (ADR-064 item 3, family Navigation,
// docs/specs/components/Pagination.md). Controlled like `SegmentedControl`: the caller owns `page`
// (1-based) and writes it in `onChange(page)`. Layout, left to right: Previous, page 1, a gap
// glyph, a window of three pages around the current one, a gap glyph, the last page, Next. The
// subset has no numeric loop (a `.map` needs a list), so the window is a fixed set of
// conditionally drawn `PaginationPage`s (PaginationPage.tsx) computed from `page` and `pageCount`;
// the gap glyph appears when at least one page is skipped on that side, and a gap that hides
// exactly one page is accepted. Parts: `tpg`, `tpg-btn`, `tpg-gap`, from `pagination.css`.
//
// Accessibility: a `group` named by `label` (no `navigation` role token yet) holding `button`s:
// Previous and Next named by `prevLabel`/`nextLabel`, each page named "<pageLabel> <n>"; the current
// page reports `aria-current="page"`. Previous is `aria-disabled` on page 1 and Next on the last
// page; `disabled` disables every control. A disabled control, and a click on the current page,
// never call `onChange`. Enter and Space click a `button` (the runtime's keyboard synthesis).

import { PaginationPage } from "./PaginationPage";

export type PaginationProps = {
  label: string;
  page?: int;
  pageCount: int;
  onChange?: (page: int) => void;
  disabled?: boolean;
  prevLabel?: string;
  nextLabel?: string;
  pageLabel?: string;
};

export function Pagination({
  label,
  page = 1,
  pageCount,
  onChange,
  disabled = false,
  prevLabel = "Previous page",
  nextLabel = "Next page",
  pageLabel = "Page",
}: PaginationProps) {
  const prevOff = disabled || page <= 1;
  const nextOff = disabled || page >= pageCount;
  const start = page - 1 < 2 ? 2 : page - 1 > pageCount - 3 ? (
    pageCount - 3 < 2 ? 2 : pageCount - 3
  ) : page - 1;
  const mid = start + 1;
  const end = start + 2;
  return (
    <View role="group" aria-label={label} className="tpg">
      <View
        role="button"
        tabIndex={0}
        aria-label={prevLabel}
        aria-disabled={prevOff}
        className={`tpg-btn tpg-nav ${prevOff ? "tpg-disabled" : "tpg-enabled"}`}
        onClick={() => !prevOff && onChange(page - 1)}
      >
        <Text aria-hidden={true}>‹</Text>
      </View>
      {pageCount >= 1 && (
        <PaginationPage
          n={1}
          current={page === 1}
          disabled={disabled}
          pageLabel={pageLabel}
          onSelect={() => onChange(1)}
        />
      )}
      {start > 2 && <Text aria-hidden={true} className="tpg-gap">…</Text>}
      {start <= pageCount - 1 && (
        <PaginationPage
          n={start}
          current={page === start}
          disabled={disabled}
          pageLabel={pageLabel}
          onSelect={() => onChange(start)}
        />
      )}
      {mid <= pageCount - 1 && (
        <PaginationPage
          n={mid}
          current={page === mid}
          disabled={disabled}
          pageLabel={pageLabel}
          onSelect={() => onChange(mid)}
        />
      )}
      {end <= pageCount - 1 && (
        <PaginationPage
          n={end}
          current={page === end}
          disabled={disabled}
          pageLabel={pageLabel}
          onSelect={() => onChange(end)}
        />
      )}
      {end < pageCount - 1 && <Text aria-hidden={true} className="tpg-gap">…</Text>}
      {pageCount > 1 && (
        <PaginationPage
          n={pageCount}
          current={page === pageCount}
          disabled={disabled}
          pageLabel={pageLabel}
          onSelect={() => onChange(pageCount)}
        />
      )}
      <View
        role="button"
        tabIndex={0}
        aria-label={nextLabel}
        aria-disabled={nextOff}
        className={`tpg-btn tpg-nav ${nextOff ? "tpg-disabled" : "tpg-enabled"}`}
        onClick={() => !nextOff && onChange(page + 1)}
      >
        <Text aria-hidden={true}>›</Text>
      </View>
    </View>
  );
}
