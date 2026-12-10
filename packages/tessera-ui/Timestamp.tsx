// SPDX-License-Identifier: MIT

// `Timestamp`, a formatted date and time of the Instrument library (docs/specs/components/Timestamp.md).
// `date` is an int `yyyymmdd` (0 = none, shows `emptyLabel`) and `time` an int `hhmm` (24-hour, with
// `showTime`). `format` is `date` (default, "8 Dec 2026"), `short` ("8 Dec") or `iso` ("2026-12-08"); the
// month names are the `months` prop (twelve words, so the owner localises them: no locale tables in the
// subset). Same-zone only; no zone, relative ("3 hours ago") or locale logic, which needs a clock the
// component does not have (the owner formats those and uses `Text`). Hovering the text shows the full
// ISO date and time in a `Tooltip` (the hover card's first row). `copyable` adds a `CopyButton`
// (`onCopy`, `copied`, `failed` as in CopyButton: the owner performs the copy). Parts: `tts`,
// `tts-text`, `tts-day`, `tts-month`, `tts-year`, `tts-iso`, `tts-time`, `tts-empty` and `tts-copy`, from
// `timestamp.css`.
//
// Accessibility: a `group` named by `label` ("Created") whose text reads in order; the tooltip is a
// description (Tooltip's contract), never the only place the date appears. The copy button is a
// focusable `button` named `copyLabel`.

import { CopyButton } from "./CopyButton";
import { Tooltip } from "./Tooltip";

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
}: TimestampProps) {
  const has = date > 0;
  const y = toInt(floor(date / 10000));
  const m = toInt(floor((date - 10000 * y) / 100));
  const d = date - 10000 * y - 100 * m;
  const hh = toInt(floor(time / 100));
  const mm = time - 100 * hh;
  const clock = `${hh < 10 ? "0" : ""}${hh}:${mm < 10 ? "0" : ""}${mm}`;
  const iso = `${y}-${m < 10 ? "0" : ""}${m}-${d < 10 ? "0" : ""}${d} ${clock}`;
  return (
    <View role="group" aria-label={label} className="tts">
      <Tooltip text={has ? iso : emptyLabel}>
        <View className="tts-text">
          <Text className="tts-empty" style={{ display: has ? "none" : "flex" }}>{emptyLabel}</Text>
          <Text className="tts-iso" style={{ display: has && format === "iso" ? "flex" : "none" }}>
            {`${y}-${m < 10 ? "0" : ""}${m}-${d < 10 ? "0" : ""}${d}`}
          </Text>
          <Text className="tts-day" style={{ display: has && format !== "iso" ? "flex" : "none" }}>
            {d}
          </Text>
          {months.slice(m - 1, has && format !== "iso" ? m : m - 1).map((name) => (
            <Text key={name} className="tts-month">{name}</Text>
          ))}
          <Text
            className="tts-year"
            style={{ display: has && format === "date" ? "flex" : "none" }}
          >
            {y}
          </Text>
          <Text className="tts-time" style={{ display: has && showTime ? "flex" : "none" }}>
            {clock}
          </Text>
        </View>
      </Tooltip>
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
