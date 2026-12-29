// SPDX-License-Identifier: MIT

// `Rating`, the star rating control of the Instrument library (v1-widget-set.md section 5). One
// focusable `slider` (like `Range`, role-based, so the accessibility tree reports `aria-valuenow`,
// `aria-valuemin` 0 and `aria-valuemax` = `max`) draws up to five stars. Right/Up add one step,
// Left/Down subtract it, Home and End jump to 0 and `max`; the step is 1, or 0.5 with `half`.
// A pointer click on a star sets the value to that star; with `half` each star has a left half
// (n - 0.5) and a right half (n) as two separate hit boxes, so no pointer coordinates are read.
//
// The value is a `float` (0 to `max`). Uncontrolled by default: it starts at `defaultValue`. With
// `controlled` the caller owns it: the stars show `value` and the next value goes out through
// `onChange(value: float)` (a scalar callback prop), which also fires when uncontrolled and only
// when the value changes. `readOnly` shows the value and ignores input but stays focusable;
// `disabled` is `aria-disabled` (the runtime skips the node) and dims it. A locked Rating never calls
// `onChange`. `max` is 1 to 5: the subset has no loop over a count, so the five stars are written
// out and a star beyond `max` is not rendered. Parts: `trt`, `trt-star`, `trt-half`, `trt-glyph` from
// `rating.css`; the state classes are `trt-on`/`trt-off` on a glyph, `trt-readonly` and `trt-disabled`.

import { KeyEvent, useState } from "tessera";
import { Icon } from "./Icon";

export type RatingProps = {
  label: string;
  max?: int;
  half?: boolean;
  defaultValue?: double;
  value?: double;
  controlled?: boolean;
  readOnly?: boolean;
  disabled?: boolean;
  onChange?: (value: float) => void;
};

export function Rating({
  label,
  max = 5,
  half = false,
  defaultValue = 0,
  value = 0,
  controlled = false,
  readOnly = false,
  disabled = false,
  onChange,
}: RatingProps) {
  const [own, setOwn] = useState<double>(defaultValue);
  const top: double = toFloat(clamp(max, 1, 5));
  const step: double = half ? 0.5 : 1.0;
  const cut: double = half ? 0.5 : 0.0;
  const locked = disabled || readOnly;
  const current: double = clamp(controlled ? value : own, 0.0, top);
  // "Did the value change" is compared in whole 1/1024 units (a power of two, so the scaling is exact),
  // not with `!==` on doubles, which would test bit equality (TESSERA_NUM_FLOAT_EQUALITY).
  const currentQ = toInt(current * 1024.0);
  const cutQ = toInt(cut * 1024.0);
  return (
    <View
      role="slider"
      tabIndex={0}
      aria-label={label}
      aria-disabled={disabled}
      aria-readonly={readOnly}
      aria-valuenow={current}
      aria-valuemin={0.0}
      aria-valuemax={top}
      className={`trt ${disabled ? "trt-disabled" : readOnly ? "trt-readonly" : "trt-enabled"}`}
      onKeyDown={(e: KeyEvent) => {
        const next: double = locked ? current : e.key === "ArrowRight" ||
          e.key === "ArrowUp" ? clamp(current + step, 0.0, top) : e.key === "ArrowLeft" ||
          e.key === "ArrowDown" ? clamp(
            current - step,
            0.0,
            top
          ) : e.key === "Home" ? 0.0 : e.key === "End" ? top : current;
        toInt(next * 1024.0) !== currentQ && onChange(next);
        setOwn(next);
      }}
    >
      {(
        <View className="trt-star">
          <View
            className="trt-half trt-half-l"
            onClick={() => {
              !locked && 1024 - cutQ !== currentQ && onChange(1.0 - cut);
              !locked && setOwn(1.0 - cut);
            }}
          >
            <View className={`trt-glyph trt-glyph-l ${current >= 1.0 - cut ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
          <View
            className="trt-half trt-half-r"
            onClick={() => {
              !locked && 1024 !== currentQ && onChange(1.0);
              !locked && setOwn(1.0);
            }}
          >
            <View className={`trt-glyph trt-glyph-r ${current >= 1.0 ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
        </View>
      )}
      {max >= 2 && (
        <View className="trt-star">
          <View
            className="trt-half trt-half-l"
            onClick={() => {
              !locked && 2048 - cutQ !== currentQ && onChange(2.0 - cut);
              !locked && setOwn(2.0 - cut);
            }}
          >
            <View className={`trt-glyph trt-glyph-l ${current >= 2.0 - cut ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
          <View
            className="trt-half trt-half-r"
            onClick={() => {
              !locked && 2048 !== currentQ && onChange(2.0);
              !locked && setOwn(2.0);
            }}
          >
            <View className={`trt-glyph trt-glyph-r ${current >= 2.0 ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
        </View>
      )}
      {max >= 3 && (
        <View className="trt-star">
          <View
            className="trt-half trt-half-l"
            onClick={() => {
              !locked && 3072 - cutQ !== currentQ && onChange(3.0 - cut);
              !locked && setOwn(3.0 - cut);
            }}
          >
            <View className={`trt-glyph trt-glyph-l ${current >= 3.0 - cut ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
          <View
            className="trt-half trt-half-r"
            onClick={() => {
              !locked && 3072 !== currentQ && onChange(3.0);
              !locked && setOwn(3.0);
            }}
          >
            <View className={`trt-glyph trt-glyph-r ${current >= 3.0 ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
        </View>
      )}
      {max >= 4 && (
        <View className="trt-star">
          <View
            className="trt-half trt-half-l"
            onClick={() => {
              !locked && 4096 - cutQ !== currentQ && onChange(4.0 - cut);
              !locked && setOwn(4.0 - cut);
            }}
          >
            <View className={`trt-glyph trt-glyph-l ${current >= 4.0 - cut ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
          <View
            className="trt-half trt-half-r"
            onClick={() => {
              !locked && 4096 !== currentQ && onChange(4.0);
              !locked && setOwn(4.0);
            }}
          >
            <View className={`trt-glyph trt-glyph-r ${current >= 4.0 ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
        </View>
      )}
      {max >= 5 && (
        <View className="trt-star">
          <View
            className="trt-half trt-half-l"
            onClick={() => {
              !locked && 5120 - cutQ !== currentQ && onChange(5.0 - cut);
              !locked && setOwn(5.0 - cut);
            }}
          >
            <View className={`trt-glyph trt-glyph-l ${current >= 5.0 - cut ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
          <View
            className="trt-half trt-half-r"
            onClick={() => {
              !locked && 5120 !== currentQ && onChange(5.0);
              !locked && setOwn(5.0);
            }}
          >
            <View className={`trt-glyph trt-glyph-r ${current >= 5.0 ? "trt-on" : "trt-off"}`}>
              <Icon name="tabler:star-filled" />
            </View>
          </View>
        </View>
      )}
    </View>
  );
}
