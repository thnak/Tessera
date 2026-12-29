// SPDX-License-Identifier: MIT

// `DataGrid`, the frame of the data grid of the Instrument library (ADR-109, issue #1531,
// docs/specs/components/DataGrid.md). It owns no data and no state: the caller keeps the rows, the
// sort, the page and the selection and passes them in (controlled, like `Pagination`). The Children
// slot holds one `DataGridHeader` (DataGridHeader.tsx) and the body, which is either a
// `VirtualList role="rowgroup"` of row components (a long scrolling grid; it takes no
// `focusGroup`, so its rows are tab stops and `move_row_cursor` is the roving model) or a plain
// `View role="rowgroup" focusGroup="vertical"` of `DataGridRow`s (one page of a paged grid).
//
// What the frame adds: the table roles and counts, the `density`, a loading overlay and an empty
// overlay over the rows, and a footer with `Pagination` and a "first-last of total" summary when
// `pageSize` is above 0. Client and server paging are the same here: the grid reports `onPageChange`
// and the caller slices its own list (client) or fetches the page and sets `loading` (server).
// `total` is the row count of the whole result. Parts: `tdg`, `tdg-frame`, `tdg-grid`,
// `tdg-overlay`, `tdg-foot`, `tdg-summary`, from `datagrid.css`.
//
// Scrolling: with `scroll` the frame fills the height its parent gives it and only the body
// scrolls, so the header row stays at the top of the frame (the sticky header: it is outside the
// scroll container, no position trick is needed). Give the body `class="tdg-body"` as before.
//
// Accessibility: the container is a `grid` (ARIA grid, an alias of the table role in the
// accessibility tree, ADR-109), or a `treegrid` with `tree` (what `TreeTable` sets), named by `label` with `aria-rowcount` (rows plus the
// header), `aria-colcount`, `aria-multiselectable` and `aria-busy`; rows are `row`, header cells
// `columnheader`, body cells `gridcell`. The loading
// overlay is a `status` named by `loadingLabel` and the empty one a `status` named by `emptyLabel`.

import { Children } from "tessera";
import { Pagination } from "./Pagination";

export type DataGridProps = {
  label: string;
  total: int;
  columnCount: int;
  density?: string;
  scroll?: boolean;
  tree?: boolean;
  selectable?: string;
  loading?: boolean;
  loadingLabel?: string;
  emptyLabel?: string;
  page?: int;
  pageSize?: int;
  onPageChange?: (page: int) => void;
  pagesLabel?: string;
  ofLabel?: string;
  children: Children;
};

export function DataGrid({
  label,
  total,
  columnCount,
  density = "comfortable",
  scroll = false,
  tree = false,
  selectable = "none",
  loading = false,
  loadingLabel = "Loading",
  emptyLabel = "No rows",
  page = 1,
  pageSize = 0,
  onPageChange,
  pagesLabel = "Pages",
  ofLabel = "of",
  children,
}: DataGridProps) {
  const size = pageSize > 0 ? pageSize : 1;
  const pageCount = clamp(toInt(floor((total + size - 1) / size)), 1, 1000000);
  const first = total === 0 ? 0 : (page - 1) * size + 1;
  const last = clamp(page * size, 0, total);
  return (
    <View className={`tdg ${density === "compact" ? "tdg-compact" : "tdg-comfortable"} ${scroll ? "tdg-scroll" : "tdg-flow"}`}>
      <View className="tdg-frame">
        <View
          role={tree ? "treegrid" : "grid"}
          aria-label={label}
          aria-rowcount={total + 1}
          aria-colcount={columnCount}
          aria-multiselectable={selectable === "multiple"}
          aria-busy={loading}
          className="tdg-grid"
        >
          {children}
        </View>
        {loading && (
          <View role="status" aria-label={loadingLabel} className="tdg-overlay tdg-loading">
            <Text>{loadingLabel}</Text>
          </View>
        )}
        {!loading && total === 0 && (
          <View role="status" aria-label={emptyLabel} className="tdg-overlay tdg-empty">
            <Text>{emptyLabel}</Text>
          </View>
        )}
      </View>
      {pageSize > 0 && (
        <View className="tdg-foot">
          <Text role="status" className="tdg-summary">
            {`${first}-${last} ${ofLabel} ${total}`}
          </Text>
          <Pagination
            label={pagesLabel}
            page={page}
            pageCount={pageCount}
            onChange={onPageChange}
          />
        </View>
      )}
    </View>
  );
}
