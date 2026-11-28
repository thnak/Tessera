// SPDX-License-Identifier: MIT

// `Range`, the styled slider of the Instrument library (issue #1041, ADR-059 group E, the target
// of `input type="range"`). It keeps its integer value in `[min, max]` and exposes it as
// `aria-valuenow`, `aria-valuemin` and `aria-valuemax` on one focusable `slider`; arrows add
// `step`, PageUp/PageDown ten steps, Home/End jump to the bounds, a pointer press or drag maps the
// node-local `e.x` over the width to a step-snapped value (the rules of primitives/Slider.tsx).
//
// Uncontrolled by default: the value starts at `defaultValue`. With `controlled` the caller owns it:
// the slider shows `value` and reports the next value through `onChange(value: int)` (a scalar
// callback prop, component-model-v1.md section 3, #1069); `onChange` also fires when uncontrolled.
// It is called only when the value changes, before the slider's own state moves (a handler's
// statements run in order, and `current` reads that state). `disabled` is reported as `aria-disabled`, which makes
// the runtime skip the node for focus and input (as for primitives/Slider.tsx, #1051).
//
// It restates the primitive's handlers instead of composing it: the primitive keeps the value in
// state its children cannot read, so a fill and a thumb could not follow it, and a component cannot
// forward its `{children}` slot into another component's slot (ir-v1.md section 3.4). Parts:
// `trng-track`, `trng-fill`, `trng-thumb`, `trng-rest`, from `range.css`.

import { KeyEvent, PointerEvent, SizeChangeEvent, useState } from "tessera";

export type RangeProps = {
  label: string;
  min?: int;
  max?: int;
  step?: int;
  defaultValue?: int;
  value?: int;
  controlled?: boolean;
  disabled?: boolean;
  onChange?: (value: int) => void;
};

export function Range({
  label,
  min = 0,
  max = 100,
  step = 1,
  defaultValue = 0,
  value = 0,
  controlled = false,
  disabled = false,
  onChange,
}: RangeProps) {
  const [own, setOwn] = useState<int>(defaultValue);
  const [width, setWidth] = useState<float>(0);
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
      className="trng"
      onSizeChange={(e: SizeChangeEvent) => setWidth(e.width)}
      onPointerDown={(e: PointerEvent) => {
        setDragging(true);
        const next = clamp(
          min + toInt(
            round((clamp(e.x / width, toFloat(0), toFloat(1)) * (max - min)) / step)
          ) * step,
          min,
          max
        );
        width > 0 && next !== current && onChange(next);
        width > 0 && setOwn(next);
      }}
      onPointerMove={(e: PointerEvent) => {
        const next = clamp(
          min + toInt(
            round((clamp(e.x / width, toFloat(0), toFloat(1)) * (max - min)) / step)
          ) * step,
          min,
          max
        );
        dragging && width > 0 && next !== current && onChange(next);
        dragging && width > 0 && setOwn(next);
      }}
      onPointerUp={() => setDragging(false)}
      onKeyDown={(e: KeyEvent) => {
        const next = e.key === "ArrowRight" ||
          e.key === "ArrowUp" ? clamp(current + step, min, max) : e.key === "ArrowLeft" ||
          e.key === "ArrowDown" ? clamp(current - step, min, max) : e.key === "PageUp" ? clamp(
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
      <View className="trng-track">
        <View className="trng-fill" style={{ flexGrow: clamp(current - min, 0, max - min) }}></View>
        <View className="trng-thumb"></View>
        <View className="trng-rest" style={{ flexGrow: clamp(max - current, 0, max - min) }}></View>
      </View>
    </View>
  );
}
