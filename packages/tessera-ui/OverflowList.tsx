// SPDX-License-Identifier: MIT

// `OverflowList`, a one-line row that shows the items that fit and a "+N" indicator for the rest
// (ADR-064 item 7, docs/specs/components/OverflowList.md). It measures with the `useOverflow`
// behavior hook (docs/specs/use-overflow-v1.md): `count` is how many leading children fit beside the
// reserved indicator slot. A V1 component has one Children slot, so the row cannot drop the children
// past `count` from the tree; it clips them (`overflow: hidden`, no wrap) and the indicator reports
// how many are cut. `total` is the number of children the caller passes, `reserved` the indicator
// width in px and `gap` the item gap in px. Before the first layout `count` is 0, so the first
// frame shows the indicator alone. Parts: `tol`, `tol-items`, `tol-more` and `tol-more-label`, from
// `overflow-list.css`.
//
// Accessibility: a `list` named by `label`; the indicator is a `status` read as "N more".

import { Children, useOverflow, useRef } from "tessera";

export type OverflowListProps = {
  label: string;
  total: int;
  reserved?: int;
  gap?: int;
  children: Children;
};

export function OverflowList({
  label,
  total,
  reserved = 56,
  gap = 8,
  children,
}: OverflowListProps) {
  const row = useRef<View>(null);
  const overflow = useOverflow(row, { reserved: reserved, gap: gap });
  const hidden = clamp(total - overflow.count, 0, total);
  return (
    <View role="list" aria-label={label} className="tol">
      <View ref={row} className="tol-items">{children}</View>
      <View
        role="status"
        aria-label={`${hidden} more`}
        className="tol-more"
        style={{ display: overflow.overflowing && hidden > 0 ? "flex" : "none" }}
      >
        <Text className="tol-more-label">{`+${hidden}`}</Text>
      </View>
    </View>
  );
}
