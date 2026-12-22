// SPDX-License-Identifier: MIT

// `RangeMonth`, one month block of a `RangeCalendar` (RangeCalendar.tsx,
// docs/specs/components/RangeCalendar.md): a head (optional previous and next buttons, the month name
// and year), the weekday row and six `RangeRow`s. Stateless apart from its week list: the shown
// month, the range and the callbacks belong to RangeCalendar, so two blocks can sit side by side
// (the first with the previous button, the second with the next). The month arithmetic (days in the
// month, weekday of the 1st by Zeller's congruence, the civil day number `base` for the span rule)
// is the same pure expressions as Calendar.tsx and is proved against `tessera::time::DateOnly` by
// `range_time_math`; there is no `%` in the code generator, so every remainder is
// `x - n * floor(x / n)`. The grid is a `focusGroup="both"`; PageUp/PageDown move the month and Escape
// while a first click waits cancels it (`onCancel`) and prevents the default, so a popup around the
// grid stays open. Parts: `trc-month`, `trc-head`, `trc-nav`,
// `trc-title`, `trc-grid`, `trc-weekday`.

import { KeyEvent, useState } from "tessera";
import { RangeRow } from "./RangeRow";

export type RangeMonthProps = {
  label: string;
  year: int;
  month: int;
  firstDay: int;
  weekdays: string[];
  monthNames: string[];
  showPrev: boolean;
  showNext: boolean;
  prevOff: boolean;
  nextOff: boolean;
  prevLabel: string;
  nextLabel: string;
  anchorN: int;
  rs: int;
  re: int;
  today: int;
  min: int;
  max: int;
  minDays: int;
  maxDays: int;
  disabled: boolean;
  startLabel: string;
  endLabel: string;
  onPrev: () => void;
  onNext: () => void;
  onCancel: () => void;
  onSelect: (value: int) => void;
  onHover: (value: int) => void;
};

export function RangeMonth({
  label,
  year,
  month,
  firstDay,
  weekdays,
  monthNames,
  showPrev,
  showNext,
  prevOff,
  nextOff,
  prevLabel,
  nextLabel,
  anchorN,
  rs,
  re,
  today,
  min,
  max,
  minDays,
  maxDays,
  disabled,
  startLabel,
  endLabel,
  onPrev,
  onNext,
  onCancel,
  onSelect,
  onHover,
}: RangeMonthProps) {
  const [rows, setRows] = useState<int[]>([0, 1, 2, 3, 4, 5]);
  const first = clamp(firstDay, 0, 6);
  const y4 = year - 4 * toInt(floor(year / 4));
  const y100 = year - 100 * toInt(floor(year / 100));
  const y400 = year - 400 * toInt(floor(year / 400));
  const leap = (y4 === 0 && y100 !== 0) || y400 === 0;
  const dim = month === 2 ? (leap ? 29 : 28) : month === 4 ||
    month === 6 ||
    month === 9 ||
    month === 11 ? 30 : 31;
  const zm = month < 3 ? month + 12 : month;
  const zy = month < 3 ? year - 1 : year;
  const zj = toInt(floor(zy / 100));
  const zk = zy - 100 * zj;
  const zs = 1 + toInt(floor(13 * (zm + 1) / 5)) + zk + toInt(floor(zk / 4)) + toInt(
    floor(zj / 4)
  ) + 5 * zj;
  const zh = zs - 7 * toInt(floor(zs / 7));
  const dow = zh + 6 - 7 * toInt(floor((zh + 6) / 7));
  const lead = dow - first + 7 - 7 * toInt(floor((dow - first + 7) / 7));
  const cy = month < 3 ? year - 1 : year;
  const cm = month < 3 ? month + 9 : month - 3;
  const base = 365 * cy + toInt(floor(cy / 4)) - toInt(floor(cy / 100)) + toInt(
    floor(cy / 400)
  ) + toInt(floor((153 * cm + 2) / 5));
  return (
    <View
      role="group"
      aria-label={`${label}, ${year}-${month < 10 ? "0" : ""}${month}`}
      className="trc-month"
    >
      <View className="trc-head">
        <View
          role="button"
          tabIndex={0}
          aria-label={prevLabel}
          aria-disabled={prevOff}
          aria-hidden={!showPrev}
          className={`trc-nav ${showPrev ? (prevOff ? "trc-nav-disabled" : "trc-nav-enabled") : "trc-nav-hidden"}`}
          onClick={() => showPrev && !prevOff && onPrev()}
        >
          <Text aria-hidden={true}>‹</Text>
        </View>
        <View role="status" aria-live="polite" className="trc-title">
          {monthNames.slice(month - 1, month).map((name) => (
            <Text key={name} className="trc-month-name">{name}</Text>
          ))}
          <Text className="trc-year">{year}</Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-label={nextLabel}
          aria-disabled={nextOff}
          aria-hidden={!showNext}
          className={`trc-nav ${showNext ? (nextOff ? "trc-nav-disabled" : "trc-nav-enabled") : "trc-nav-hidden"}`}
          onClick={() => showNext && !nextOff && onNext()}
        >
          <Text aria-hidden={true}>›</Text>
        </View>
      </View>
      <View
        role="grid"
        aria-label={label}
        focusGroup="both"
        windowing="off"
        className="trc-grid"
        onKeyDown={(e: KeyEvent) => {
          e.key === "PageUp" && showPrev && !prevOff && onPrev();
          e.key === "PageDown" && showNext && !nextOff && onNext();
          (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
          if (e.key === "Escape" && anchorN > 0) {
            e.preventDefault();
            onCancel();
          }
        }}
      >
        <View role="row" className="trc-row trc-weekdays">
          {weekdays.slice(first, 7).map((d) => (
            <View key={d} role="columnheader" aria-label={d} className="trc-weekday">
              <Text>{d}</Text>
            </View>
          ))}
          {weekdays.slice(0, first).map((d) => (
            <View key={d} role="columnheader" aria-label={d} className="trc-weekday">
              <Text>{d}</Text>
            </View>
          ))}
        </View>
        {rows.map((row) => (
          <RangeRow
            key={row}
            row={row}
            lead={lead}
            dim={dim}
            year={year}
            month={month}
            base={base}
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
            onSelect={onSelect}
            onHover={onHover}
          />
        ))}
      </View>
    </View>
  );
}
