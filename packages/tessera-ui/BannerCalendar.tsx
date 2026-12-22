// SPDX-License-Identifier: MIT

// `BannerCalendar`, a month calendar with a banner picture and a caption for each month
// (docs/specs/components/BannerCalendar.md). It is `Calendar`'s month grid (same props and date key
// `yyyymmdd`, 0 = none; same keyboard and ARIA) with a banner stage above it. The subset has no
// dynamic image source (an `Image` `src` is a literal), so the pictures are the children: the owner
// writes twelve `BannerSlide`s (BannerSlide.tsx), each around an `Image`, and the calendar reports the
// shown month through `onMonthChange(yyyymm)` so the owner passes it to the slides as `view`.
// `bannerCaptions` holds twelve captions (January first, each unique; fewer or none shows none) and
// the caption of the shown month is drawn under the picture (the pictures carry their own `alt`).
// A month change swaps the stage between two alternating classes whose same-named-but-distinct @keyframes make the new banner fade and rise in (removed under reduced motion).
// The month grid composes `CalendarRow` and `CalendarDay` with their public props (their `tcal-*`
// parts come from calendar.css) and the header and weekday parts are `Calendar`'s. Own parts: `tbnc`,
// `tbnc-stage`, `tbnc-caption`, `tbnc-body`, from `banner-calendar.css`.

import { KeyEvent, useState } from "tessera";
import { CalendarRow } from "./CalendarRow";

export type BannerCalendarProps = {
  label: string;
  value?: int;
  defaultValue?: int;
  controlled?: boolean;
  today?: int;
  viewDate?: int;
  min?: int;
  max?: int;
  firstDay?: int;
  weekdays?: string[];
  monthNames?: string[];
  bannerCaptions?: string[];
  prevLabel?: string;
  nextLabel?: string;
  disabled?: boolean;
  children: Children;
  onChange?: (value: int) => void;
  onPick?: (value: int) => void;
  onMonthChange?: (value: int) => void;
};

export function BannerCalendar({
  label,
  value = 0,
  defaultValue = 0,
  controlled = false,
  today = 0,
  viewDate = 0,
  min = 0,
  max = 0,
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
  bannerCaptions = [],
  prevLabel = "Previous month",
  nextLabel = "Next month",
  disabled = false,
  children,
  onChange,
  onPick,
  onMonthChange,
}: BannerCalendarProps) {
  const seed = viewDate > 0 ? viewDate : value > 0 ? value : defaultValue > 0 ? defaultValue : today > 0 ? today : 19700101;
  const [viewY, setViewY] = useState<int>(toInt(floor(seed / 10000)));
  const [viewM, setViewM] = useState<int>(
    toInt(floor((seed - 10000 * toInt(floor(seed / 10000))) / 100))
  );
  const [own, setOwn] = useState<int>(defaultValue);
  const [rows, setRows] = useState<int[]>([0, 1, 2, 3, 4, 5]);
  const current = controlled ? value : own;
  const first = clamp(firstDay, 0, 6);
  const y4 = viewY - 4 * toInt(floor(viewY / 4));
  const y100 = viewY - 100 * toInt(floor(viewY / 100));
  const y400 = viewY - 400 * toInt(floor(viewY / 400));
  const leap = (y4 === 0 && y100 !== 0) || y400 === 0;
  const dim = viewM === 2 ? (leap ? 29 : 28) : viewM === 4 ||
    viewM === 6 ||
    viewM === 9 ||
    viewM === 11 ? 30 : 31;
  const zm = viewM < 3 ? viewM + 12 : viewM;
  const zy = viewM < 3 ? viewY - 1 : viewY;
  const zj = toInt(floor(zy / 100));
  const zk = zy - 100 * zj;
  const zs = 1 + toInt(floor(13 * (zm + 1) / 5)) + zk + toInt(floor(zk / 4)) + toInt(
    floor(zj / 4)
  ) + 5 * zj;
  const zh = zs - 7 * toInt(floor(zs / 7));
  const dow = zh + 6 - 7 * toInt(floor((zh + 6) / 7));
  const lead = dow - first + 7 - 7 * toInt(floor((dow - first + 7) / 7));
  const ym = viewY * 100 + viewM;
  const prevOff = min > 0 && ym <= toInt(floor(min / 100));
  const nextOff = max > 0 && ym >= toInt(floor(max / 100));
  return (
    <View role="group" aria-label={label} className="tbnc">
      <View className={`tbnc-stage ${viewM - 2 * toInt(floor(viewM / 2)) === 0 ? "tbnc-stage-a" : "tbnc-stage-b"}`}>
        {children}
        {bannerCaptions.slice(viewM - 1, viewM).map((c) => (
          <Text key={c} className="tbnc-caption">{c}</Text>
        ))}
      </View>
      <View className="tbnc-body">
        <View className="tcal-head">
          <View
            role="button"
            tabIndex={0}
            aria-label={prevLabel}
            aria-disabled={prevOff}
            className={`tcal-nav ${prevOff ? "tcal-nav-disabled" : "tcal-nav-enabled"}`}
            onClick={() => {
              !prevOff &&
                onMonthChange(viewM === 1 ? (viewY - 1) * 100 + 12 : viewY * 100 + viewM - 1);
              !prevOff && setViewY(viewM === 1 ? viewY - 1 : viewY);
              !prevOff && setViewM(viewM === 1 ? 12 : viewM - 1);
            }}
          >
            <Text aria-hidden={true}>‹</Text>
          </View>
          <View role="status" aria-live="polite" className="tcal-title">
            {monthNames.slice(viewM - 1, viewM).map((name) => (
              <Text key={name} className="tcal-month">{name}</Text>
            ))}
            <Text className="tcal-year tcal-year-after">{viewY}</Text>
          </View>
          <View
            role="button"
            tabIndex={0}
            aria-label={nextLabel}
            aria-disabled={nextOff}
            className={`tcal-nav ${nextOff ? "tcal-nav-disabled" : "tcal-nav-enabled"}`}
            onClick={() => {
              !nextOff &&
                onMonthChange(viewM === 12 ? (viewY + 1) * 100 + 1 : viewY * 100 + viewM + 1);
              !nextOff && setViewY(viewM === 12 ? viewY + 1 : viewY);
              !nextOff && setViewM(viewM === 12 ? 1 : viewM + 1);
            }}
          >
            <Text aria-hidden={true}>›</Text>
          </View>
        </View>
        <View
          role="grid"
          aria-label={label}
          focusGroup="both"
          windowing="off"
          className="tcal-grid"
          onKeyDown={(e: KeyEvent) => {
            (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
            e.key === "PageUp" &&
              !prevOff &&
              onMonthChange(viewM === 1 ? (viewY - 1) * 100 + 12 : viewY * 100 + viewM - 1);
            e.key === "PageUp" && !prevOff && setViewY(viewM === 1 ? viewY - 1 : viewY);
            e.key === "PageUp" && !prevOff && setViewM(viewM === 1 ? 12 : viewM - 1);
            e.key === "PageDown" &&
              !nextOff &&
              onMonthChange(viewM === 12 ? (viewY + 1) * 100 + 1 : viewY * 100 + viewM + 1);
            e.key === "PageDown" && !nextOff && setViewY(viewM === 12 ? viewY + 1 : viewY);
            e.key === "PageDown" && !nextOff && setViewM(viewM === 12 ? 1 : viewM + 1);
          }}
        >
          <View role="row" className="tcal-row tcal-weekdays">
            {weekdays.slice(first, 7).map((d) => (
              <View key={d} role="columnheader" aria-label={d} className="tcal-weekday">
                <Text>{d}</Text>
              </View>
            ))}
            {weekdays.slice(0, first).map((d) => (
              <View key={d} role="columnheader" aria-label={d} className="tcal-weekday">
                <Text>{d}</Text>
              </View>
            ))}
          </View>
          {rows.map((row) => (
            <CalendarRow
              key={row}
              row={row}
              lead={lead}
              dim={dim}
              year={viewY}
              month={viewM}
              value={current}
              today={today}
              min={min}
              max={max}
              disabled={disabled}
              onSelect={(k: int) => {
                !disabled && k !== current && onChange(k);
                !disabled && setOwn(k);
                !disabled && onPick(k);
              }}
            />
          ))}
        </View>
      </View>
    </View>
  );
}
