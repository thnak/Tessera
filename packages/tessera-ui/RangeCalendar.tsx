// SPDX-License-Identifier: MIT

// `RangeCalendar`, the two-click date range grid of the Instrument library
// (docs/specs/components/RangeCalendar.md): one or two month blocks (`RangeMonth.tsx`) over a shared
// two-click state machine. The first click picks the anchor, the second completes the range: a second
// day before the anchor swaps the two, so `start <= end` always. While the anchor waits, hovering or
// focusing a day previews the range from the anchor to it. `min`/`max` bound the days; `minDays` and
// `maxDays` (inclusive day counts, `maxDays` 0 = unbounded) disable the days that would make the span
// too short or too long. A day is an `int` key `yyyymmdd`, 0 = none (as Calendar.tsx).
//
// State: uncontrolled from `defaultStart`/`defaultEnd`, or `controlled` with `start`/`end`. A completed
// pick reports `onStartChange(lo)` then `onEndChange(hi)` (each only when it changed; scalar callbacks
// carry one int, so the pair is two events, the second marks the completion); `onComplete()` fires once
// after both. The anchor is internal: until the second click the committed range stays as it was, so
// the caller never sees a half range. Escape while an anchor waits cancels it. The month shown starts
// at `viewDate`, else the start, else `today`, else 1970-01; `months` is 1 or 2 (consecutive); the
// head buttons stop at the month of `min`/`max`. Always six week rows per block; a row with no day is
// hidden. Names are props (no locale in the component). Parts: `trc`, `trc-months` plus RangeMonth's,
// RangeRow's and RangeDay's, from `rangecalendar.css`.

import { useState } from "tessera";
import { RangeMonth } from "./RangeMonth";

export type RangeCalendarProps = {
  label: string;
  start?: int;
  end?: int;
  defaultStart?: int;
  defaultEnd?: int;
  controlled?: boolean;
  today?: int;
  viewDate?: int;
  min?: int;
  max?: int;
  minDays?: int;
  maxDays?: int;
  months?: int;
  firstDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  prevLabel?: string;
  nextLabel?: string;
  startLabel?: string;
  endLabel?: string;
  disabled?: boolean;
  onStartChange?: (value: int) => void;
  onEndChange?: (value: int) => void;
  onComplete?: () => void;
};

export function RangeCalendar({
  label,
  start = 0,
  end = 0,
  defaultStart = 0,
  defaultEnd = 0,
  controlled = false,
  today = 0,
  viewDate = 0,
  min = 0,
  max = 0,
  minDays = 1,
  maxDays = 0,
  months = 1,
  firstDay = 1,
  weekdays = ["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"],
  monthNames = [
    "January",
    "February",
    "March",
    "April",
    "May",
    "June",
    "July",
    "August",
    "September",
    "October",
    "November",
    "December",
  ],
  prevLabel = "Previous month",
  nextLabel = "Next month",
  startLabel = "Range start",
  endLabel = "Range end",
  disabled = false,
  onStartChange,
  onEndChange,
  onComplete,
}: RangeCalendarProps) {
  const seed = viewDate > 0 ? viewDate : start > 0 ? start : defaultStart > 0 ? defaultStart : today > 0 ? today : 19700101;
  const [viewY, setViewY] = useState<int>(toInt(floor(seed / 10000)));
  const [viewM, setViewM] = useState<int>(
    toInt(floor((seed - 10000 * toInt(floor(seed / 10000))) / 100))
  );
  const [ownS, setOwnS] = useState<int>(defaultStart);
  const [ownE, setOwnE] = useState<int>(defaultEnd);
  const [anchor, setAnchor] = useState<int>(0);
  const [hover, setHover] = useState<int>(0);
  const curS = controlled ? start : ownS;
  const curE = controlled ? end : ownE;
  const two = months === 2;
  const rs = anchor > 0 ? (hover > 0 && hover < anchor ? hover : anchor) : curS;
  const re = anchor > 0 ? (hover > anchor ? hover : anchor) : curE;
  const ay = toInt(floor(anchor / 10000));
  const am = toInt(floor((anchor - 10000 * ay) / 100));
  const ad = anchor - 10000 * ay - 100 * am;
  const cy = am < 3 ? ay - 1 : ay;
  const cm = am < 3 ? am + 9 : am - 3;
  const anchorN = anchor > 0 ? 365 * cy + toInt(floor(cy / 4)) - toInt(floor(cy / 100)) + toInt(
    floor(cy / 400)
  ) + toInt(floor((153 * cm + 2) / 5)) + ad : 0;
  const ym = viewY * 100 + viewM;
  const lastY = viewM === 12 ? viewY + 1 : viewY;
  const lastM = viewM === 12 ? 1 : viewM + 1;
  const ymLast = two ? lastY * 100 + lastM : ym;
  const prevOff = min > 0 && ym <= toInt(floor(min / 100));
  const nextOff = max > 0 && ymLast >= toInt(floor(max / 100));
  return (
    <View role="group" aria-label={label} className="trc">
      <View className="trc-months">
        <RangeMonth
          label={label}
          year={viewY}
          month={viewM}
          firstDay={firstDay}
          weekdays={weekdays}
          monthNames={monthNames}
          showPrev={true}
          showNext={!two}
          prevOff={prevOff}
          nextOff={nextOff}
          prevLabel={prevLabel}
          nextLabel={nextLabel}
          anchorN={anchorN}
          rs={rs}
          re={re}
          today={today}
          min={min}
          max={max}
          minDays={minDays}
          maxDays={maxDays}
          disabled={disabled}
          startLabel={startLabel}
          endLabel={endLabel}
          onPrev={() => {
            setViewY(viewM === 1 ? viewY - 1 : viewY);
            setViewM(viewM === 1 ? 12 : viewM - 1);
          }}
          onNext={() => {
            setViewY(viewM === 12 ? viewY + 1 : viewY);
            setViewM(viewM === 12 ? 1 : viewM + 1);
          }}
          onCancel={() => {
            setAnchor(0);
            setHover(0);
          }}
          onSelect={(k: int) => {
            const lo = anchor > 0 && k < anchor ? k : anchor > 0 ? anchor : k;
            const hi = anchor > 0 && k < anchor ? anchor : k;
            anchor === 0 && !disabled && setAnchor(k);
            anchor === 0 && !disabled && setHover(k);
            anchor > 0 && !disabled && setOwnS(lo);
            anchor > 0 && !disabled && setOwnE(hi);
            anchor > 0 && !disabled && lo !== curS && onStartChange(lo);
            anchor > 0 && !disabled && hi !== curE && onEndChange(hi);
            anchor > 0 && !disabled && onComplete();
            anchor > 0 && !disabled && setAnchor(0);
            anchor > 0 && !disabled && setHover(0);
          }}
          onHover={(k: int) => anchor > 0 && k !== hover && setHover(k)}
        />
        {two && (
          <RangeMonth
            label={label}
            year={lastY}
            month={lastM}
            firstDay={firstDay}
            weekdays={weekdays}
            monthNames={monthNames}
            showPrev={false}
            showNext={true}
            prevOff={prevOff}
            nextOff={nextOff}
            prevLabel={prevLabel}
            nextLabel={nextLabel}
            anchorN={anchorN}
            rs={rs}
            re={re}
            today={today}
            min={min}
            max={max}
            minDays={minDays}
            maxDays={maxDays}
            disabled={disabled}
            startLabel={startLabel}
            endLabel={endLabel}
            onPrev={() => {
              setViewY(viewM === 1 ? viewY - 1 : viewY);
              setViewM(viewM === 1 ? 12 : viewM - 1);
            }}
            onNext={() => {
              setViewY(viewM === 12 ? viewY + 1 : viewY);
              setViewM(viewM === 12 ? 1 : viewM + 1);
            }}
            onCancel={() => {
              setAnchor(0);
              setHover(0);
            }}
            onSelect={(k: int) => {
              const lo = anchor > 0 && k < anchor ? k : anchor > 0 ? anchor : k;
              const hi = anchor > 0 && k < anchor ? anchor : k;
              anchor === 0 && !disabled && setAnchor(k);
              anchor === 0 && !disabled && setHover(k);
              anchor > 0 && !disabled && setOwnS(lo);
              anchor > 0 && !disabled && setOwnE(hi);
              anchor > 0 && !disabled && lo !== curS && onStartChange(lo);
              anchor > 0 && !disabled && hi !== curE && onEndChange(hi);
              anchor > 0 && !disabled && onComplete();
              anchor > 0 && !disabled && setAnchor(0);
              anchor > 0 && !disabled && setHover(0);
            }}
            onHover={(k: int) => anchor > 0 && k !== hover && setHover(k)}
          />
        )}
      </View>
    </View>
  );
}
