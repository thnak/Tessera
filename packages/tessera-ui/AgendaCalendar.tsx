// SPDX-License-Identifier: MIT

// `AgendaCalendar`, a month grid with event dots and the agenda of the selected day below it
// (docs/specs/components/AgendaCalendar.md). The grid is `Calendar`'s (same props and date key
// `yyyymmdd`, 0 = none; same keyboard, ARIA and header) built from `AgendaRow` and `AgendaDay`, which add
// event dots. Events are parallel lists: `eventDays[i]` is the day of event i and `eventKinds[i]` its
// kind (1 to 4 pick a dot colour, 0 neutral); a day shows its first `maxDots` events (default 3). The
// agenda is a second pair of parallel lists, `agendaLabels[i]` on `agendaDays[i]` (with optional
// `agendaKinds`): the selected day's entries are listed in written order, and when it has none, or no
// day is selected, a polite status says so (`emptyLabel`, `pickLabel`). The two pairs are separate so
// a grid can mark days (a holiday list, a busy flag) without agenda text. Both are scanned per day cell
// and per entry (a `filter` each), sized for a few dozen events a month (see the spec).
// Parts: `tag`, `tag-agenda`, `tag-agenda-title`, `tag-empty`, plus the day parts; the header parts are
// calendar.css's `tcal-*`; the sheet is `agenda-calendar.css`.

import { KeyEvent, useState } from "tessera";
import { AgendaItem } from "./AgendaItem";
import { AgendaRow } from "./AgendaRow";

export type AgendaCalendarProps = {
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
  eventDays?: int[];
  eventKinds?: int[];
  maxDots?: int;
  agendaLabels?: string[];
  agendaDays?: int[];
  agendaKinds?: int[];
  agendaTitle?: string;
  eventsLabel?: string;
  emptyLabel?: string;
  pickLabel?: string;
  prevLabel?: string;
  nextLabel?: string;
  disabled?: boolean;
  onChange?: (value: int) => void;
  onPick?: (value: int) => void;
};

export function AgendaCalendar({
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
  eventDays = [],
  eventKinds = [],
  maxDots = 3,
  agendaLabels = [],
  agendaDays = [],
  agendaKinds = [],
  agendaTitle = "Agenda",
  eventsLabel = "events",
  emptyLabel = "No events",
  pickLabel = "Select a day to see its events",
  prevLabel = "Previous month",
  nextLabel = "Next month",
  disabled = false,
  onChange,
  onPick,
}: AgendaCalendarProps) {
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
  const agendaCount = length(agendaDays.filter((d) => d === current));
  const cy = toInt(floor(current / 10000));
  const cm = toInt(floor((current - 10000 * cy) / 100));
  const cd = current - 10000 * cy - 100 * cm;
  return (
    <View role="group" aria-label={label} className="tag">
      <View className="tcal-head">
        <View
          role="button"
          tabIndex={0}
          aria-label={prevLabel}
          aria-disabled={prevOff}
          className={`tcal-nav ${prevOff ? "tcal-nav-disabled" : "tcal-nav-enabled"}`}
          onClick={() => {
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
          e.key === "PageUp" && !prevOff && setViewY(viewM === 1 ? viewY - 1 : viewY);
          e.key === "PageUp" && !prevOff && setViewM(viewM === 1 ? 12 : viewM - 1);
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
          <AgendaRow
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
            eventDays={eventDays}
            eventKinds={eventKinds}
            maxDots={maxDots}
            eventsLabel={eventsLabel}
            onSelect={(k: int) => {
              !disabled && k !== current && onChange(k);
              !disabled && setOwn(k);
              !disabled && onPick(k);
            }}
          />
        ))}
      </View>
      <View role="region" aria-label={agendaTitle} className="tag-agenda">
        <Text className="tag-agenda-title">
          {current > 0 ? `${agendaTitle} ${cy}-${cm < 10 ? "0" : ""}${cm}-${cd < 10 ? "0" : ""}${cd}` : agendaTitle}
        </Text>
        <View role="list" aria-label={agendaTitle} className="tag-list">
          {agendaLabels.map((text, i) => (
            <AgendaItem
              key={i}
              text={text}
              at={i}
              days={agendaDays}
              kinds={agendaKinds}
              sel={current}
            />
          ))}
        </View>
        <View role="status" aria-live="polite" className="tag-empty">
          <Text>{current === 0 ? pickLabel : agendaCount === 0 ? emptyLabel : ""}</Text>
        </View>
      </View>
    </View>
  );
}
