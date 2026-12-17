// SPDX-License-Identifier: MIT

// `RangeSlider`, the two-thumb slider of the Instrument library (v1-widget-set.md section 5). It is
// the `Range` look with a low and a high value, `min <= low <= high <= max` always. It does not
// compose `primitives/Slider` twice: a Slider maps a pointer to its own whole width, so two stacked
// sliders would let only the top one hear the pointer, and two side-by-side ones could not pass the
// other's value. Instead one `group` owns the pointer (the same `onSizeChange` width, press and
// drag mapping as Slider) and picks the nearer thumb on a press (the low one when the press is left
// of `low`, the high one when it is right of `high`); a drag then keeps moving that thumb, clamped
// against the other. Each thumb is its own focusable `slider` named "<label> minimum" and
// "<label> maximum" with `aria-valuenow/min/max` (the low thumb's max is the high value and the
// high thumb's min is the low value) and the Slider keys: arrows by `step`, PageUp/PageDown ten
// steps, Home/End to the thumb's bounds.
//
// Uncontrolled by default: the values start at `defaultLow` and `defaultHigh`. With `controlled` the
// caller owns them (`low`, `high`) and the next value goes out through `onChangeLow(value: int)` or
// `onChangeHigh(value: int)` (two scalar callbacks, because a callback carries one scalar); both
// also fire when uncontrolled and only when that value changes. `disabled` is `aria-disabled`.
// Parts: `trs`, `trs-track`, `trs-rest`, `trs-fill`, `trs-thumb` from `range-slider.css`.

import { KeyEvent, PointerEvent, SizeChangeEvent, useState } from "tessera";

export type RangeSliderProps = {
  label: string;
  min?: int;
  max?: int;
  step?: int;
  defaultLow?: int;
  defaultHigh?: int;
  low?: int;
  high?: int;
  controlled?: boolean;
  disabled?: boolean;
  onChangeLow?: (value: int) => void;
  onChangeHigh?: (value: int) => void;
};

export function RangeSlider({
  label,
  min = 0,
  max = 100,
  step = 1,
  defaultLow = 0,
  defaultHigh = 100,
  low = 0,
  high = 100,
  controlled = false,
  disabled = false,
  onChangeLow,
  onChangeHigh,
}: RangeSliderProps) {
  const [ownLow, setOwnLow] = useState<int>(defaultLow);
  const [ownHigh, setOwnHigh] = useState<int>(defaultHigh);
  const [width, setWidth] = useState<double>(0);
  const [active, setActive] = useState<int>(0);
  const curHigh = clamp(controlled ? high : ownHigh, min, max);
  const curLow = clamp(controlled ? low : ownLow, min, curHigh);
  return (
    <View
      role="group"
      aria-label={label}
      className={`trs ${disabled ? "trs-disabled" : "trs-enabled"}`}
      onSizeChange={(e: SizeChangeEvent) => setWidth(e.width)}
      onPointerDown={(e: PointerEvent) => {
        const v = clamp(
          min + toInt(
            round((clamp(e.x / width, toFloat(0), toFloat(1)) * (max - min)) / step)
          ) * step,
          min,
          max
        );
        const pickLow = v < curLow || (v <= curHigh && v - curLow < curHigh - v);
        const nextLow = clamp(v, min, curHigh);
        const nextHigh = clamp(v, curLow, max);
        setActive(pickLow ? 1 : 2);
        !disabled && width > 0 && pickLow && nextLow !== curLow && onChangeLow(nextLow);
        !disabled && width > 0 && pickLow && setOwnLow(nextLow);
        !disabled && width > 0 && !pickLow && nextHigh !== curHigh && onChangeHigh(nextHigh);
        !disabled && width > 0 && !pickLow && setOwnHigh(nextHigh);
      }}
      onPointerMove={(e: PointerEvent) => {
        const v = clamp(
          min + toInt(
            round((clamp(e.x / width, toFloat(0), toFloat(1)) * (max - min)) / step)
          ) * step,
          min,
          max
        );
        const nextLow = clamp(v, min, curHigh);
        const nextHigh = clamp(v, curLow, max);
        !disabled && width > 0 && active === 1 && nextLow !== curLow && onChangeLow(nextLow);
        !disabled && width > 0 && active === 1 && setOwnLow(nextLow);
        !disabled && width > 0 && active === 2 && nextHigh !== curHigh && onChangeHigh(nextHigh);
        !disabled && width > 0 && active === 2 && setOwnHigh(nextHigh);
      }}
      onPointerUp={() => setActive(0)}
    >
      <View className="trs-track">
        <View className="trs-rest" style={{ flexGrow: clamp(curLow - min, 0, max - min) }}></View>
        <View
          role="slider"
          tabIndex={0}
          aria-label={`${label} minimum`}
          aria-disabled={disabled}
          aria-valuenow={curLow}
          aria-valuemin={min}
          aria-valuemax={curHigh}
          className="trs-thumb"
          onKeyDown={(e: KeyEvent) => {
            const next = e.key === "ArrowRight" ||
              e.key === "ArrowUp" ? clamp(curLow + step, min, curHigh) : e.key === "ArrowLeft" ||
              e.key === "ArrowDown" ? clamp(
                curLow - step,
                min,
                curHigh
              ) : e.key === "PageUp" ? clamp(
                curLow + step * 10,
                min,
                curHigh
              ) : e.key === "PageDown" ? clamp(
                curLow - step * 10,
                min,
                curHigh
              ) : e.key === "Home" ? min : e.key === "End" ? curHigh : curLow;
            next !== curLow && onChangeLow(next);
            setOwnLow(next);
          }}
        ></View>
        <View
          className="trs-fill"
          style={{ flexGrow: clamp(curHigh - curLow, 0, max - min) }}
        ></View>
        <View
          role="slider"
          tabIndex={0}
          aria-label={`${label} maximum`}
          aria-disabled={disabled}
          aria-valuenow={curHigh}
          aria-valuemin={curLow}
          aria-valuemax={max}
          className="trs-thumb"
          onKeyDown={(e: KeyEvent) => {
            const next = e.key === "ArrowRight" ||
              e.key === "ArrowUp" ? clamp(curHigh + step, curLow, max) : e.key === "ArrowLeft" ||
              e.key === "ArrowDown" ? clamp(
                curHigh - step,
                curLow,
                max
              ) : e.key === "PageUp" ? clamp(
                curHigh + step * 10,
                curLow,
                max
              ) : e.key === "PageDown" ? clamp(
                curHigh - step * 10,
                curLow,
                max
              ) : e.key === "Home" ? curLow : e.key === "End" ? max : curHigh;
            next !== curHigh && onChangeHigh(next);
            setOwnHigh(next);
          }}
        ></View>
        <View className="trs-rest" style={{ flexGrow: clamp(max - curHigh, 0, max - min) }}></View>
      </View>
    </View>
  );
}
