// SPDX-License-Identifier: MIT

// `Slider`, the slider-value behavior primitive (issue #236). It draws nothing: one focusable
// `slider` View that owns an int value in `[min, max]` and exposes it as `aria-valuenow`,
// `aria-valuemin` and `aria-valuemax`. Right/Up add `step`, Left/Down subtract it (Left and Right
// trade places where `direction` is `rtl`, as for a browser's range input; a styled slider mirrors
// itself with a transform, which the pointer mapping reads through), PageUp/PageDown move ten
// steps, Home and End jump to the bounds; the value is clamped. `disabled` is reported as
// `aria-disabled` (#1051); the runtime then skips the node for focus, but pointer events still
// arrive, so the pointer handlers check `disabled` themselves.
//
// Uncontrolled by default: the value starts at `defaultValue`. With `controlled` the caller owns it:
// the slider shows `value` and every change goes out through `onChange(value: int)` (a scalar
// callback prop, component-model-v1.md section 3, #1069), which is also called uncontrolled. It is
// called only when the value changes, before the slider's own state moves (a handler's statements
// run in order and the current value is read from that state). A styled component composes it
// controlled: it keeps the value in its own state, so its children (a fill, a thumb) can read it
// (#1072). `className` styles the slider node itself; the node also carries `tsl-disabled` or
// `tsl-enabled` so a styled component can dim a disabled slider.
//
// Pointer events bubble, so a press on a child (a thumb, a bar) reaches the handlers here, with
// `e.x` in this node's box. Pointer drag (issue #982, on #532): `onSizeChange` stores the track width, a press starts a drag
// and every move while it lasts maps the node-local `e.x` to a fraction of the thumb's travel,
// snapped to `step` and clamped to `[min, max]`. `thumb` is the width of the drawn thumb (0 for
// none): its centre travels from `thumb / 2` to `width - thumb / 2`, so a press on the middle of the
// thumb does not move the value. A press captures its pointer implicitly, so `e.x` going below
// 0 or past the width still arrives and clamps; release ends the drag (`onPointerCancel` has no scene event type yet). Until the first layout the width is 0 and a pointer event changes nothing.

import { Children, KeyEvent, PointerEvent, SizeChangeEvent, useState } from "tessera";

export type SliderProps = {
  label: string;
  min?: int;
  max?: int;
  step?: int;
  defaultValue?: int;
  value?: int;
  controlled?: boolean;
  disabled?: boolean;
  className?: string;
  thumb?: double;
  onChange?: (value: int) => void;
  children: Children;
};

export function Slider({
  label,
  min = 0,
  max = 100,
  step = 1,
  defaultValue = 0,
  value = 0,
  controlled = false,
  disabled = false,
  className = "",
  thumb = 0,
  onChange,
  children,
}: SliderProps) {
  const [own, setOwn] = useState<int>(defaultValue);
  const [width, setWidth] = useState<double>(0);
  const [dragging, setDragging] = useState<boolean>(false);
  const current = clamp(controlled ? value : own, min, max);
  return (
    <View
      role="slider"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      aria-valuenow={current}
      aria-valuemin={min}
      aria-valuemax={max}
      className={`${className} ${disabled ? "tsl-disabled" : "tsl-enabled"}`}
      onSizeChange={(e: SizeChangeEvent) => setWidth(e.width)}
      onPointerDown={(e: PointerEvent) => {
        setDragging(!disabled);
        const next = clamp(
          min + toInt(
            round(
              (
                clamp((e.x - thumb / 2) / (width - thumb), toFloat(0), toFloat(1)) * (max - min)
              ) / step
            )
          ) * step,
          min,
          max
        );
        !disabled && width > thumb && next !== current && onChange(next);
        !disabled && width > thumb && setOwn(next);
      }}
      onPointerMove={(e: PointerEvent) => {
        const next = clamp(
          min + toInt(
            round(
              (
                clamp((e.x - thumb / 2) / (width - thumb), toFloat(0), toFloat(1)) * (max - min)
              ) / step
            )
          ) * step,
          min,
          max
        );
        dragging && !disabled && width > thumb && next !== current && onChange(next);
        dragging && !disabled && width > thumb && setOwn(next);
      }}
      onPointerUp={() => setDragging(false)}
      onKeyDown={(e: KeyEvent) => {
        const more = e.key === "ArrowUp" ||
          (e.rtl ? e.key === "ArrowLeft" : e.key === "ArrowRight");
        const less = e.key === "ArrowDown" ||
          (e.rtl ? e.key === "ArrowRight" : e.key === "ArrowLeft");
        const next = more ? clamp(current + step, min, max) : less ? clamp(
          current - step,
          min,
          max
        ) : e.key === "PageUp" ? clamp(
          current + step * 10,
          min,
          max
        ) : e.key === "PageDown" ? clamp(
          current - step * 10,
          min,
          max
        ) : e.key === "Home" ? min : e.key === "End" ? max : current;
        next !== current && onChange(next);
        setOwn(next);
      }}
    >
      {children}
    </View>
  );
}
