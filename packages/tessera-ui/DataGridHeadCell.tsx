// SPDX-License-Identifier: MIT

// `DataGridHeadCell`, one column header of a `DataGrid` (DataGrid.tsx,
// docs/specs/components/DataGrid.md). `width` is the column width in px (0 = share the free width
// equally); the body cells of the column take the same `width`. `pin` (`"none"`, `"start"`,
// `"end"`) and `colIndex` (1-based `aria-colindex`, 0 = not stated) are as on `DataGridCell`;
// `reorderable` adds a move handle: Left and Right on the focused handle, or a pointer drag across
// whole columns, call `onMove(delta)` with the number of positions (the caller applies it with
// `ColumnLayout::move_by`, which keeps the column inside its pinned zone). `sortable` makes the label a
// button that calls `onSort` (the caller cycles ascending, descending, none and passes the result
// back as `sort`: `"none"`, `"ascending"` or `"descending"`). `resizable` (with a `width` above 0)
// adds a drag handle at the inline end: a pointer drag, or Left and Right on the focused handle (a
// step of 16 px), calls `onResize(width)` with the new width clamped to `minWidth`..`maxWidth`.
// The width is the caller's state, so the header and its cells stay in step. In a right-to-left
// page the handle is on the left edge and the drags and arrows of both handles mirror.
//
// Accessibility: a `columnheader` named `label` with `aria-sort`; the sort button is named "<label>,
// sorted ascending|descending" or just the label (focus lands on the button, not the header), the handle is a `separator` named "<resizeLabel> <label>" with `aria-valuenow` (the
// width) and its bounds; the move handle is a `button` named "<moveLabel> <label>". Parts: `tdg-cell`,
// `tdg-hcell`, `tdg-sortbtn`, `tdg-sorticon`, `tdg-grip`, `tdg-mover`, `tdg-align-<align>`,
// `tdg-pin-start`, `tdg-pin-end`, from `datagrid.css`.

import { useState, KeyEvent, PointerEvent } from "tessera";
import { Icon } from "./Icon";

export type DataGridHeadCellProps = {
  label: string;
  width?: int;
  align?: string;
  sortable?: boolean;
  sort?: string;
  onSort?: () => void;
  resizable?: boolean;
  minWidth?: int;
  maxWidth?: int;
  resizeLabel?: string;
  onResize?: (width: int) => void;
  pin?: string;
  pinOffset?: int;
  colIndex?: int;
  reorderable?: boolean;
  moveLabel?: string;
  onMove?: (delta: int) => void;
};

export function DataGridHeadCell({
  label,
  width = 0,
  align = "start",
  sortable = false,
  sort = "none",
  onSort,
  resizable = false,
  minWidth = 48,
  maxWidth = 640,
  resizeLabel = "Resize",
  onResize,
  pin = "none",
  pinOffset = 0,
  colIndex = 0,
  reorderable = false,
  moveLabel = "Move column",
  onMove,
}: DataGridHeadCellProps) {
  const [moving, setMoving] = useState<double>(0);
  const [drag, setDrag] = useState<bool>(false);
  const [grab, setGrab] = useState<double>(0);
  const grip = resizable && width > 0;
  return (
    <View
      role="columnheader"
      aria-label={label}
      aria-sort={sort}
      aria-colindex={colIndex}
      className={`tdg-cell tdg-hcell ${width > 0 ? "tdg-fixed" : "tdg-flex"} tdg-align-${align} tdg-pin-${pin}`}
      style={{
        width: width > 0 ? `${width}px` : "auto",
        left: pin === "start" ? `${pinOffset}px` : "auto",
        right: pin === "end" ? `${pinOffset}px` : "auto",
      }}
    >
      {reorderable && (
        <View
          role="button"
          tabIndex={0}
          aria-label={`${moveLabel} ${label}`}
          className="tdg-mover"
          onPointerDown={(e: PointerEvent) => setMoving(e.x)}
          onPointerUp={(e: PointerEvent) => {
            const towardEnd = e.rtl ? moving - e.x : e.x - moving;
            const step = toInt(round(towardEnd / (width > 0 ? width : 120)));
            step !== 0 && onMove(step);
          }}
          onKeyDown={(e: KeyEvent) => {
            (e.rtl ? e.key === "ArrowRight" : e.key === "ArrowLeft") && onMove(-1);
            (e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight") && onMove(1);
          }}
        >
          <Text aria-hidden={true}>||</Text>
        </View>
      )}
      {sortable && (
        <View
          role="button"
          tabIndex={0}
          aria-label={sort === "ascending" ? `${label}, sorted ascending` : sort === "descending" ? `${label}, sorted descending` : label}
          className={`tdg-sortbtn ${sort === "none" ? "tdg-sort-none" : "tdg-sort-on"}`}
          onClick={() => onSort()}
        >
          <Text>{label}</Text>
          {sort === "ascending" && (
            <View aria-hidden={true} className="tdg-sorticon">
              <Icon name="tabler:caret-up-filled" size="sm" />
            </View>
          )}
          {sort === "descending" && (
            <View aria-hidden={true} className="tdg-sorticon">
              <Icon name="tabler:caret-down-filled" size="sm" />
            </View>
          )}
        </View>
      )}
      {!sortable && <Text>{label}</Text>}
      {grip && (
        <View
          role="separator"
          tabIndex={0}
          aria-label={`${resizeLabel} ${label}`}
          aria-valuenow={width}
          aria-valuemin={minWidth}
          aria-valuemax={maxWidth}
          className={`tdg-grip ${drag ? "tdg-grip-active" : "tdg-grip-idle"}`}
          onPointerDown={(e: PointerEvent) => {
            setDrag(true);
            setGrab(e.x);
          }}
          onPointerMove={(e: PointerEvent) => {
            const towardEnd = e.rtl ? grab - e.x : e.x - grab;
            drag && onResize(clamp(width + toInt(round(towardEnd)), minWidth, maxWidth));
          }}
          onPointerUp={() => setDrag(false)}
          onKeyDown={(e: KeyEvent) => {
            const narrower = e.rtl ? e.key === "ArrowRight" : e.key === "ArrowLeft";
            const wider = e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight";
            narrower && onResize(clamp(width - 16, minWidth, maxWidth));
            wider && onResize(clamp(width + 16, minWidth, maxWidth));
          }}
        ></View>
      )}
    </View>
  );
}
