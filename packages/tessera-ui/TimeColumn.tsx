// SPDX-License-Identifier: MIT

// `TimeColumn`, one scrolling column of a `TimePanel` (TimePanel.tsx,
// docs/specs/components/TimePicker.md): a `listbox` of `TimeCell`s (TimeCell.tsx) for the hours
// (`kind` 0, 24 or 12 rows), the minutes (1) or seconds (2) in steps of `step` (1 to 30), or the
// AM/PM pair (3). The listbox is a `focusGroup="vertical"`: one Tab stop, Up/Down rove over the
// enabled options, Home/End jump to the ends. Typeahead: digit keys build the value (two digits
// within the column's range, else the digit alone restarts the buffer); a minute or second is
// snapped down to the step, an hour is read as written (12-hour: 1 to 12, 12 = row 0) and the AM/PM
// half is kept; the result is clamped into `[min, max]` as a pick is. The buffer is not cleared by
// time (no timer in TSX): a third digit starts again. Time and key rules are TimeCell's. Parts:
// `ttm-col`, `ttm-col-label`, `ttm-list`.

import { KeyEvent, useState } from "tessera";
import { TimeCell } from "./TimeCell";

export type TimeColumnProps = {
  label: string;
  kind: int;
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

export function TimeColumn({
  label,
  kind,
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
}: TimeColumnProps) {
  const [cells, setCells] = useState<int[]>([
    0,
    1,
    2,
    3,
    4,
    5,
    6,
    7,
    8,
    9,
    10,
    11,
    12,
    13,
    14,
    15,
    16,
    17,
    18,
    19,
    20,
    21,
    22,
    23,
    24,
    25,
    26,
    27,
    28,
    29,
    30,
    31,
    32,
    33,
    34,
    35,
    36,
    37,
    38,
    39,
    40,
    41,
    42,
    43,
    44,
    45,
    46,
    47,
    48,
    49,
    50,
    51,
    52,
    53,
    54,
    55,
    56,
    57,
    58,
    59,
  ]);
  const [buf, setBuf] = useState<int>(0);
  const [bufN, setBufN] = useState<int>(0);
  const st = clamp(step, 1, 30);
  const count = kind === 0 ? (twelve ? 12 : 24) : kind === 3 ? 2 : toInt(floor((59 + st) / st));
  const top = kind === 0 ? (twelve ? 12 : 23) : 59;
  const lo = min;
  const hi = max > 0 ? max : seconds ? 235959 : 2359;
  const pm = h >= 12;
  return (
    <View role="group" aria-label={label} className="ttm-col">
      <Text aria-hidden={true} className="ttm-col-label">{label}</Text>
      <View
        role="listbox"
        aria-label={label}
        focusGroup="vertical"
        windowing="off"
        className="ttm-list"
        onKeyDown={(e: KeyEvent) => {
          const digit = kind < 3 ? (
            e.key === "0" ? 0 : e.key === "1" ? 1 : e.key === "2" ? 2 : e.key === "3" ? 3 : e.key === "4" ? 4 : e.key === "5" ? 5 : e.key === "6" ? 6 : e.key === "7" ? 7 : e.key === "8" ? 8 : e.key === "9" ? 9 : 10
          ) : 10;
          const two = bufN === 1 && buf * 10 + digit <= top;
          const tr = two ? buf * 10 + digit : digit;
          const hv = twelve ? (tr === 12 ? 0 : tr) + (pm ? 12 : 0) : tr;
          const sv = tr - st * toInt(floor(tr / st));
          const nh = kind === 0 ? hv : has ? h : toInt(floor(lo / (seconds ? 10000 : 100)));
          const nm = kind === 1 ? sv : has ? mi : 0;
          const ns = kind === 2 ? sv : has ? s : 0;
          const raw = seconds ? nh * 10000 + nm * 100 + ns : nh * 100 + nm;
          const ok = digit < 10 && !disabled && (kind !== 0 || !twelve || tr >= 1) && tr <= top;
          ok && onSelect(clamp(raw, lo, hi));
          digit < 10 && setBuf(tr);
          digit < 10 && setBufN(two ? 0 : 1);
        }}
      >
        {cells.slice(0, count).map((i) => (
          <TimeCell
            key={i}
            kind={kind}
            i={i}
            step={st}
            twelve={twelve}
            has={has}
            h={h}
            mi={mi}
            s={s}
            seconds={seconds}
            min={min}
            max={max}
            amLabel={amLabel}
            pmLabel={pmLabel}
            disabled={disabled}
            onSelect={onSelect}
          />
        ))}
      </View>
    </View>
  );
}
