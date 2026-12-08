// SPDX-License-Identifier: MIT

// `TimeCell`, one option of a `TimeColumn` (TimeColumn.tsx, docs/specs/components/TimePicker.md).
// A time is an `int` `hhmm` (`hhmmss` when `seconds`), 999999 = none (midnight is a valid 0; any value above 235959 is no time). `kind` is
// the column: 0 hour, 1 minute, 2 second, 3 meridiem (AM/PM). `i` is the cell's index in its column;
// `h`, `mi`, `s` are the value's parts (0 when `has` is false). The cell derives its own value `v`,
// whether it is selected, and whether the whole hour, minute or second lies outside `min`/`max`
// (disabled, `aria-disabled`, skipped by the arrow keys). A pick builds the new time from the cell and
// the other parts, clamps it into `[min, max]` (an hour change may need a different minute) and calls
// `onSelect(key)`. In a 12-hour column the hour row 0 shows 12 and an AM/PM column flips the 12-hour
// half (+/- 12 h). There is no `%` in the code generator: every remainder is `x - n * floor(x / n)`.
// `option` is not keyboard-activatable by the runtime, so the cell handles Enter and Space itself.
// Parts: `ttm-opt`, `ttm-opt-<state>`.

import { KeyEvent } from "tessera";

export type TimeCellProps = {
  kind: int;
  i: int;
  step: int;
  twelve: boolean;
  has: boolean;
  h: int;
  mi: int;
  s: int;
  seconds: boolean;
  min: int;
  max: int;
  amLabel: string;
  pmLabel: string;
  disabled: boolean;
  onSelect: (value: int) => void;
};

export function TimeCell({
  kind,
  i,
  step,
  twelve,
  has,
  h,
  mi,
  s,
  seconds,
  min,
  max,
  amLabel,
  pmLabel,
  disabled,
  onSelect,
}: TimeCellProps) {
  const pm = h >= 12;
  const lo = min;
  const hi = max > 0 ? max : seconds ? 235959 : 2359;
  const v = kind === 0 ? (twelve ? i + (pm ? 12 : 0) : i) : kind === 3 ? i : i * step;
  const nh = kind === 0 ? v : kind === 3 ? (i === 1 ? (pm ? h : h + 12) : pm ? h - 12 : h) : h;
  const nm = kind === 1 ? v : mi;
  const ns = kind === 2 ? v : s;
  const raw = seconds ? nh * 10000 + nm * 100 + ns : nh * 100 + nm;
  const picked = clamp(raw, lo, hi);
  const bh = has ? h : toInt(floor(lo / (seconds ? 10000 : 100)));
  const bm = has ? mi : 0;
  const sh = kind === 0 ? v : kind === 3 ? (i === 1 ? 12 : 0) : bh;
  const eh = kind === 0 ? v : kind === 3 ? (i === 1 ? 23 : 11) : bh;
  const sm = kind === 1 ? v : kind === 2 ? bm : 0;
  const em = kind === 1 ? v : kind === 2 ? bm : 59;
  const ss = kind === 2 ? v : 0;
  const es = kind === 2 ? v : 59;
  const first = seconds ? sh * 10000 + sm * 100 + ss : sh * 100 + sm;
  const last = seconds ? eh * 10000 + em * 100 + es : eh * 100 + em;
  const out = disabled || (min > 0 && last < min) || (max > 0 && first > max);
  const selected = has &&
    (kind === 0 ? h === v : kind === 1 ? mi === v : kind === 2 ? s === v : (pm ? 1 : 0) === i);
  const shown = kind === 0 && twelve ? (i === 0 ? 12 : i) : v;
  const text = kind === 3 ? (
    i === 0 ? amLabel : pmLabel
  ) : `${shown < 10 && !(kind === 0 && twelve) ? "0" : ""}${shown}`;
  return (
    <View
      role="option"
      tabIndex={0}
      aria-label={text}
      aria-selected={selected}
      aria-disabled={out}
      className={`ttm-opt ${selected ? "ttm-opt-on" : "ttm-opt-off"} ${out ? "ttm-opt-disabled" : "ttm-opt-enabled"}`}
      onClick={() => !out && onSelect(picked)}
      onKeyDown={(e: KeyEvent) => (e.key === "Enter" || e.key === " ") && !out && onSelect(picked)}
    >
      <Text className="ttm-opt-label">{text}</Text>
    </View>
  );
}
