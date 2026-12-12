// SPDX-License-Identifier: MIT

// `Timestamp`, a formatted date and time of the Instrument library (docs/specs/components/Timestamp.md).
// `date` is an int `yyyymmdd` (0 = none, shows `emptyLabel`) and `time` an int `hhmm` (24-hour, with
// `showTime`). `format` is `date` (default, "8 Dec 2026"), `short` ("8 Dec") or `iso` ("2026-12-08"); the
// month names are the `months` prop (twelve words, so the owner localises them: no locale tables in the
// subset). `relative` (issue #1611) shows the distance to the app clock instead ("5 min ago",
// "in 2 h", "just now"), read with `useNow` and refreshed every 30 s on a timer deadline; the date
// and time are local at `utcOffset` minutes east of UTC and the words are props (`nowLabel`,
// `agoLabel`, `inLabel`, `minuteLabel`, `hourLabel`, `dayLabel`). Without `relative` it arms
// nothing. No zone database or locale logic: the owner passes the offset and the words. Hovering
// the text shows the rich hover card (`HoverCard`, the #1611 follow-up): the full ISO date and time
// with the group label, and in `relative` mode also the distance to now; the trigger carries the
// same words as its accessible name, so the card stays supplementary. `copyable` adds a `CopyButton`
// (`onCopy`, `copied`, `failed` as in CopyButton: the owner performs the copy). Parts: `tts`,
// `tts-text`, `tts-day`, `tts-month`, `tts-year`, `tts-iso`, `tts-time`, `tts-empty` and `tts-copy`, from
// `timestamp.css`, plus `tts-relative` for the relative text, and `tts-card`, `tts-card-row`,
// `tts-card-label` for the hover-card rows.
//
// Accessibility: a `group` named by `label` ("Created") whose text reads in order; the hover card is
// a description (HoverCard's contract), never the only place the date appears. The copy button is a
// focusable `button` named `copyLabel`.

import { CopyButton } from "./CopyButton";
import { HoverCard } from "./HoverCard";

export type TimestampProps = {
  label: string;
  date: int;
  time?: int;
  format?: string;
  showTime?: boolean;
  months?: string[];
  emptyLabel?: string;
  copyable?: boolean;
  copyLabel?: string;
  copied?: boolean;
  failed?: boolean;
  onCopy?: () => void;
  relative?: boolean;
  utcOffset?: int;
  nowLabel?: string;
  agoLabel?: string;
  inLabel?: string;
  minuteLabel?: string;
  hourLabel?: string;
  dayLabel?: string;
};

export function Timestamp({
  label,
  date,
  time = 0,
  format = "date",
  showTime = false,
  months = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"],
  emptyLabel = "—",
  copyable = false,
  copyLabel = "Copy timestamp",
  copied = false,
  failed = false,
  onCopy,
  relative = false,
  utcOffset = 0,
  nowLabel = "just now",
  agoLabel = "ago",
  inLabel = "in",
  minuteLabel = "min",
  hourLabel = "h",
  dayLabel = "d",
}: TimestampProps) {
  const has = date > 0;
  const y = toInt(floor(date / 10000));
  const m = toInt(floor((date - 10000 * y) / 100));
  const d = date - 10000 * y - 100 * m;
  const hh = toInt(floor(time / 100));
  const mm = time - 100 * hh;
  const clock = `${hh < 10 ? "0" : ""}${hh}:${mm < 10 ? "0" : ""}${mm}`;
  const iso = `${y}-${m < 10 ? "0" : ""}${m}-${d < 10 ? "0" : ""}${d} ${clock}`;
  // Relative time: Unix milliseconds of the local date and time (days from civil, floor and
  // multiply only, as Countdown), against the app clock `useNow` reads.
  const now = useNow(relative ? 30000 : 0);
  const ay = m <= 2 ? y - 1 : y;
  const era = toInt(floor(ay / 400));
  const yoe = ay - 400 * era;
  const mp = m > 2 ? m - 3 : m + 9;
  const doy = toInt(floor((153 * mp + 2) / 5)) + d - 1;
  const days = era * 146097 + yoe * 365 + toInt(floor(yoe / 4)) - toInt(floor(yoe / 100)) + doy;
  const stampSeconds = (days - 719468) * 86400.0 + hh * 3600 + mm * 60 - utcOffset * 60;
  const delta = floor(now / 1000) - stampSeconds;
  const future = delta < 0;
  const span = future ? -delta : delta;
  const minutes = toInt(floor(span / 60));
  const hours = toInt(floor(minutes / 60));
  const dayCount = toInt(floor(hours / 24));
  const count = minutes < 60 ? minutes : hours < 24 ? hours : dayCount;
  const unit = minutes < 60 ? minuteLabel : hours < 24 ? hourLabel : dayLabel;
  const spoken = future ? `${inLabel} ${count} ${unit}` : `${count} ${unit} ${agoLabel}`;
  const ago = minutes < 1 ? nowLabel : spoken;
  const absolute = has && !relative;
  const shown = has && relative ? ago : has ? iso : emptyLabel;
  return (
    <View role="group" aria-label={label} className="tts">
      <HoverCard triggerLabel={shown}>
        <View className="tts-card">
          <View className="tts-card-row" style={{ display: has ? "flex" : "none" }}>
            <Text className="tts-card-label">{label}</Text>
            <Text>{iso}</Text>
          </View>
          <View className="tts-card-row" style={{ display: has && relative ? "flex" : "none" }}>
            <Text className="tts-card-label">{label}</Text>
            <Text>{ago}</Text>
          </View>
          <View className="tts-card-row" style={{ display: has ? "none" : "flex" }}>
            <Text className="tts-card-label">{label}</Text>
            <Text>{emptyLabel}</Text>
          </View>
        </View>
        <View className="tts-text">
          <Text className="tts-empty" style={{ display: has ? "none" : "flex" }}>{emptyLabel}</Text>
          <Text
            className="tts-iso"
            style={{ display: absolute && format === "iso" ? "flex" : "none" }}
          >
            {`${y}-${m < 10 ? "0" : ""}${m}-${d < 10 ? "0" : ""}${d}`}
          </Text>
          <Text
            className="tts-day"
            style={{ display: absolute && format !== "iso" ? "flex" : "none" }}
          >
            {d}
          </Text>
          {months.slice(m - 1, absolute && format !== "iso" ? m : m - 1).map((name) => (
            <Text key={name} className="tts-month">{name}</Text>
          ))}
          <Text
            className="tts-year"
            style={{ display: absolute && format === "date" ? "flex" : "none" }}
          >
            {y}
          </Text>
          <Text className="tts-time" style={{ display: absolute && showTime ? "flex" : "none" }}>
            {clock}
          </Text>
          <Text className="tts-relative" style={{ display: has && relative ? "flex" : "none" }}>
            {ago}
          </Text>
        </View>
      </HoverCard>
      {copyable && (
        <View className="tts-copy">
          <CopyButton
            label={copyLabel}
            onCopy={() => onCopy && onCopy()}
            copied={copied}
            failed={failed}
            size="sm"
          />
        </View>
      )}
    </View>
  );
}
