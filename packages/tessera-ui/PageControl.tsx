// SPDX-License-Identifier: MIT

// `PageControl`, the dot indicator of a paged surface of the Instrument library (ADR-064 item 3,
// family Navigation, lab package, docs/specs/components/PageControl.md): one `PageControlDot`
// (PageControlDot.tsx) per page, the current one filled. Controlled: the caller passes `current`
// (1-based) and switches the page in `onSelect(page)`. `count` is 1 to 9: the subset has no loop over
// a count, so the nine dots are written out and a dot beyond `count` is not rendered. Parts: `tpc`,
// `tpc-dot`, `tpc-on`/`tpc-off`, from `page-control.css`.
//
// Accessibility: a `group` named by `label` and a `focusGroup="horizontal"` (one Tab stop, Left and
// Right rove, Enter and Space select), each dot a `button` named "<pageLabel> n of count" with
// `aria-current="page"` on the current one.

import { PageControlDot } from "./PageControlDot";

export type PageControlProps = {
  label: string;
  count: int;
  current: int;
  onSelect: (page: int) => void;
  pageLabel?: string;
};

export function PageControl({
  label,
  count,
  current,
  onSelect,
  pageLabel = "Page",
}: PageControlProps) {
  const total: int = clamp(count, 1, 9);
  const at: int = clamp(current, 1, total);
  return (
    <View role="group" aria-label={label} focusGroup="horizontal" className="tpc">
      <PageControlDot
        n={1}
        total={total}
        current={at === 1}
        pageLabel={pageLabel}
        onSelect={() => onSelect(1)}
      />
      {total >= 2 && (
        <PageControlDot
          n={2}
          total={total}
          current={at === 2}
          pageLabel={pageLabel}
          onSelect={() => onSelect(2)}
        />
      )}
      {total >= 3 && (
        <PageControlDot
          n={3}
          total={total}
          current={at === 3}
          pageLabel={pageLabel}
          onSelect={() => onSelect(3)}
        />
      )}
      {total >= 4 && (
        <PageControlDot
          n={4}
          total={total}
          current={at === 4}
          pageLabel={pageLabel}
          onSelect={() => onSelect(4)}
        />
      )}
      {total >= 5 && (
        <PageControlDot
          n={5}
          total={total}
          current={at === 5}
          pageLabel={pageLabel}
          onSelect={() => onSelect(5)}
        />
      )}
      {total >= 6 && (
        <PageControlDot
          n={6}
          total={total}
          current={at === 6}
          pageLabel={pageLabel}
          onSelect={() => onSelect(6)}
        />
      )}
      {total >= 7 && (
        <PageControlDot
          n={7}
          total={total}
          current={at === 7}
          pageLabel={pageLabel}
          onSelect={() => onSelect(7)}
        />
      )}
      {total >= 8 && (
        <PageControlDot
          n={8}
          total={total}
          current={at === 8}
          pageLabel={pageLabel}
          onSelect={() => onSelect(8)}
        />
      )}
      {total >= 9 && (
        <PageControlDot
          n={9}
          total={total}
          current={at === 9}
          pageLabel={pageLabel}
          onSelect={() => onSelect(9)}
        />
      )}
    </View>
  );
}
