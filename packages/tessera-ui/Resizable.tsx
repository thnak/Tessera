// SPDX-License-Identifier: MIT

// `Resizable`, a box with a drag handle that changes its size (ADR-064 Layout family,
// docs/specs/components/Resizable.md): a side panel, a split pane, a docked tool. `orientation` is
// `horizontal` (default; the handle drags the width) or `vertical` (the height); `edge` is `end`
// (default; the handle sits after the content, so dragging toward the end grows it) or `start`. The
// size is in px and clamped to `min` and `max`. Uncontrolled it starts at `size` and follows the drag;
// with `controlled` the caller owns it and `onResize` reports the request. A drag moves by the
// pointer's offset inside the handle, which is incremental because the handle moves with the size.
// The handle is a keyboard slider: arrows step by `step` px (Left and Right trade places in a
// right-to-left page, where the handle is on the other side), Home and End jump to `min` and `max`.
// Parts: `tres`, `tres-body`, `tres-handle`, `tres-grab` and `tres-grip`, from `resizable.css`.
//
// Accessibility: the handle is a focusable `slider` named by `label` with `aria-valuenow`,
// `aria-valuemin` and `aria-valuemax` in px. The body is a plain container.

import { Children, KeyEvent, PointerEvent, useState } from "tessera";

export type ResizableProps = {
  label: string;
  size?: int;
  min?: int;
  max?: int;
  step?: int;
  edge?: string;
  orientation?: string;
  controlled?: boolean;
  onResize?: (size: int) => void;
  children: Children;
};

export function Resizable({
  label,
  size = 240,
  min = 80,
  max = 640,
  step = 16,
  edge = "end",
  orientation = "horizontal",
  controlled = false,
  onResize,
  children,
}: ResizableProps) {
  const [own, setOwn] = useState<int>(size);
  const [dragging, setDragging] = useState<boolean>(false);
  const [anchor, setAnchor] = useState<double>(0);
  const current = clamp(controlled ? size : own, min, max);
  const sign = edge === "start" ? -1 : 1;
  return (
    <View className={`tres tres-${orientation} tres-edge-${edge}`}>
      <View className="tres-body" style={{ flexBasis: `${current}px` }}>{children}</View>
      <View
        role="slider"
        tabIndex={0}
        aria-label={label}
        aria-valuenow={current}
        aria-valuemin={min}
        aria-valuemax={max}
        className={`tres-handle ${dragging ? "tres-handle-active" : "tres-handle-idle"}`}
        onPointerDown={(e: PointerEvent) => {
          setDragging(true);
          setAnchor(orientation === "vertical" ? e.y : e.x);
        }}
        onPointerMove={(e: PointerEvent) => {
          const delta = toInt(round((orientation === "vertical" ? e.y : e.x) - anchor));
          const next = clamp(current + sign * delta, min, max);
          dragging && next !== current && onResize && onResize(next);
          dragging && next !== current && setOwn(next);
        }}
        onPointerUp={() => setDragging(false)}
        onKeyDown={(e: KeyEvent) => {
          const right = e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight";
          const left = e.rtl ? e.key === "ArrowRight" : e.key === "ArrowLeft";
          const grow = orientation === "vertical" ? e.key === "ArrowDown" : right;
          const shrink = orientation === "vertical" ? e.key === "ArrowUp" : left;
          const towardEnd = grow ? step : shrink ? -step : 0;
          const next = e.key === "Home" ? min : e.key === "End" ? max : clamp(
            current + sign * towardEnd,
            min,
            max
          );
          next !== current && onResize && onResize(next);
          next !== current && setOwn(next);
        }}
      >
        <View className="tres-grab"><View className="tres-grip"></View></View>
      </View>
    </View>
  );
}
