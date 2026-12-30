// SPDX-License-Identifier: MIT

// `Range`, the styled slider of the Instrument library (issue #1041, ADR-059 group E, the target
// of `input type="range"`). It composes the `Slider` behavior primitive (primitives/Slider.tsx: the
// focusable `slider` with `aria-valuenow/min/max`, arrows, PageUp/PageDown, Home/End, pointer
// press and drag) and draws the fill, thumb and rest from the same value (#1072).
//
// The value lives here, not in the primitive, so the slot content can read it: the primitive is
// used controlled (`controlled`, `value={current}`) and its `onChange` writes this component's
// state. Uncontrolled by default: the value starts at `defaultValue`. With `controlled` the caller
// owns it: the slider shows `value` and reports the next value through `onChange(value: int)` (a
// scalar callback prop, component-model-v1.md section 3, #1069); `onChange` also fires when
// uncontrolled and only when the value changes. `disabled` is `aria-disabled`, which makes the
// runtime skip the node for focus and input. Parts: `trng-track`, `trng-fill`, `trng-thumb`,
// `trng-rest`, from `range.css`; the slider node carries `trng`, plus the primitive's `tsl-disabled` (dimmed in `range.css`) when disabled.

import { SizeChangeEvent, useState } from "tessera";
import { Slider } from "./primitives/Slider";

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
  const [thumb, setThumb] = useState<double>(0);
  const current = clamp(controlled ? value : own, min, max);
  return (
    <Slider
      label={label}
      min={min}
      max={max}
      step={step}
      controlled={true}
      value={current}
      disabled={disabled}
      className="trng"
      thumb={thumb}
      onChange={(v: int) => {
        onChange(v);
        setOwn(v);
      }}
    >
      <View className="trng-track">
        <View className="trng-fill" style={{ flexGrow: clamp(current - min, 0, max - min) }}></View>
        <View
          className="trng-thumb"
          onSizeChange={(e: SizeChangeEvent) => setThumb(e.width)}
        ></View>
        <View className="trng-rest" style={{ flexGrow: clamp(max - current, 0, max - min) }}></View>
      </View>
    </Slider>
  );
}
