// SPDX-License-Identifier: MIT

// `WeekStrip`, a horizontally scrollable strip of days of the Instrument library
// (docs/specs/components/WeekStrip.md): previous and next buttons around a row of `days` (7 to 14,
// default 7) day buttons, each showing its weekday name over the day of the month, with the selected
// day filled and today ringed. A date is an `int` key `yyyymmdd` (20261208), `0` meaning none, as in
// `Calendar`. The strip is a number of days counted from 1970-01-01 (the `DateOnly` day count) held in
// state: it starts at the first `firstDay` weekday on or before `viewDate`, else the value,
// `defaultValue`, `today`, else 1970-01-01, and the buttons move it a whole week (so month and year
// borders need no special case). `min`/`max` (0 = unbounded) disable days and stop the buttons when
// the strip touches the bound. `firstDay` is 0 (Sunday) to 6, default 1 (Monday, ISO 8601); the
// weekday names are the `weekdays` prop (Sunday first, unique) so the component holds no locale.
// The date arithmetic is floor and multiply only (no `%` in the code generator yet) and is proved
// against `tessera::time` by `date_views_math`.
//
// State: uncontrolled from `defaultValue`, or `controlled` with `value`; `onChange(key)` fires only
// when the pick changes, `onPick(key)` on every pick. `disabled` blocks picking and keeps the
// buttons. Keyboard: the days are a `focusGroup="horizontal"` (one Tab stop, Left/Right rove), Enter
// and Space pick, PageUp/PageDown move a week. The row sits in an `<Scroll axis="x">` so a narrow
// parent scrolls it. Parts: `twk`, `twk-title`, `twk-bar`, `twk-nav`, `twk-scroll`, `twk-days`, plus
// WeekStripDay's.

import { KeyEvent, useState } from "tessera";
import { WeekStripDay } from "./WeekStripDay";

export type WeekStripProps = {
  label: string;
  value?: int;
  defaultValue?: int;
  controlled?: boolean;
  today?: int;
  viewDate?: int;
  min?: int;
  max?: int;
  firstDay?: int;
  days?: int;
  weekdays?: string[];
  prevLabel?: string;
  nextLabel?: string;
  disabled?: boolean;
  onChange?: (value: int) => void;
  onPick?: (value: int) => void;
};

export function WeekStrip({
  label,
  value = 0,
  defaultValue = 0,
  controlled = false,
  today = 0,
  viewDate = 0,
  min = 0,
  max = 0,
  firstDay = 1,
  days = 7,
  weekdays = ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"],
  prevLabel = "Previous week",
  nextLabel = "Next week",
  disabled = false,
  onChange,
  onPick,
}: WeekStripProps) {
  const seed = viewDate > 0 ? viewDate : value > 0 ? value : defaultValue > 0 ? defaultValue : today > 0 ? today : 19700101;
  const qy0 = toInt(floor(seed / 10000));
  const qm0 = toInt(floor((seed - qy0 * 10000) / 100));
  const qd0 = seed - qy0 * 10000 - qm0 * 100;
  const qcy = qm0 < 3 ? qy0 - 1 : qy0;
  const qera = toInt(floor(qcy / 400));
  const qyoe = qcy - qera * 400;
  const qdoy = toInt(floor((153 * (qm0 > 2 ? qm0 - 3 : qm0 + 9) + 2) / 5)) + qd0 - 1;
  const qnum = qera * 146097 + qyoe * 365 + toInt(floor(qyoe / 4)) - toInt(
    floor(qyoe / 100)
  ) + qdoy - 719468;
  const first = clamp(firstDay, 0, 6);
  const qdow = (qnum + 4) - 7 * toInt(floor((qnum + 4) / 7));
  const lead = qdow - first + 7 - 7 * toInt(floor((qdow - first + 7) / 7));
  const [start, setStart] = useState<int>(qnum - lead);
  const [own, setOwn] = useState<int>(defaultValue);
  const [cols, setCols] = useState<int[]>([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13]);
  const n = clamp(days, 7, 14);
  const current = controlled ? value : own;
  const sz = start + 719468;
  const sera = toInt(floor(sz / 146097));
  const sdoe = sz - sera * 146097;
  const syoe = toInt(
    floor(
      (
        sdoe - toInt(floor(sdoe / 1460)) + toInt(floor(sdoe / 36524)) - toInt(floor(sdoe / 146096))
      ) / 365
    )
  );
  const sdoy = sdoe - (365 * syoe + toInt(floor(syoe / 4)) - toInt(floor(syoe / 100)));
  const smp = toInt(floor((5 * sdoy + 2) / 153));
  const sd = sdoy - toInt(floor((153 * smp + 2) / 5)) + 1;
  const sm = smp < 10 ? smp + 3 : smp - 9;
  const sy = syoe + sera * 400 + (sm < 3 ? 1 : 0);
  const ez = start + n - 1 + 719468;
  const eera = toInt(floor(ez / 146097));
  const edoe = ez - eera * 146097;
  const eyoe = toInt(
    floor(
      (
        edoe - toInt(floor(edoe / 1460)) + toInt(floor(edoe / 36524)) - toInt(floor(edoe / 146096))
      ) / 365
    )
  );
  const edoy = edoe - (365 * eyoe + toInt(floor(eyoe / 4)) - toInt(floor(eyoe / 100)));
  const emp = toInt(floor((5 * edoy + 2) / 153));
  const ed = edoy - toInt(floor((153 * emp + 2) / 5)) + 1;
  const em = emp < 10 ? emp + 3 : emp - 9;
  const ey = eyoe + eera * 400 + (em < 3 ? 1 : 0);
  const startKey = sy * 10000 + sm * 100 + sd;
  const endKey = ey * 10000 + em * 100 + ed;
  const prevOff = min > 0 && startKey <= min;
  const nextOff = max > 0 && endKey >= max;
  return (
    <View role="group" aria-label={label} className="twk">
      <View role="status" aria-live="polite" className="twk-title">
        <Text>
          {`${sy}-${sm < 10 ? "0" : ""}${sm}-${sd < 10 ? "0" : ""}${sd} – ${ey}-${em < 10 ? "0" : ""}${em}-${ed < 10 ? "0" : ""}${ed}`}
        </Text>
      </View>
      <View className="twk-bar">
        <View
          role="button"
          tabIndex={0}
          aria-label={prevLabel}
          aria-disabled={prevOff}
          className={`twk-nav ${prevOff ? "twk-nav-disabled" : "twk-nav-enabled"}`}
          onClick={() => !prevOff && setStart(start - 7)}
        >
          <Text aria-hidden={true}>‹</Text>
        </View>
        <Scroll axis="x" className="twk-scroll">
          <View
            role="group"
            aria-label={label}
            focusGroup="horizontal"
            windowing="off"
            className="twk-days"
            onKeyDown={(e: KeyEvent) => {
              (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
              e.key === "PageUp" && !prevOff && setStart(start - 7);
              e.key === "PageDown" && !nextOff && setStart(start + 7);
            }}
          >
            {cols.slice(0, n).map((k) => (
              <WeekStripDay
                key={k}
                day={start + k}
                value={current}
                today={today}
                min={min}
                max={max}
                weekdays={weekdays}
                disabled={disabled}
                onSelect={(v: int) => {
                  !disabled && v !== current && onChange(v);
                  !disabled && setOwn(v);
                  !disabled && onPick(v);
                }}
              />
            ))}
          </View>
        </Scroll>
        <View
          role="button"
          tabIndex={0}
          aria-label={nextLabel}
          aria-disabled={nextOff}
          className={`twk-nav ${nextOff ? "twk-nav-disabled" : "twk-nav-enabled"}`}
          onClick={() => !nextOff && setStart(start + 7)}
        >
          <Text aria-hidden={true}>›</Text>
        </View>
      </View>
    </View>
  );
}
