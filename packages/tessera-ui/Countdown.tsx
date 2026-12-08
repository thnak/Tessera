// SPDX-License-Identifier: MIT

// `Countdown`, the time left until a date and time, of the Instrument library
// (docs/specs/components/Countdown.md). It shows days, hours, minutes and (optionally) seconds in
// four cells. The target is `target` (an int `yyyymmdd`, 0 = none) at `targetTime` (an int `hhmm`,
// 24-hour, default 0). A component has no clock and the subset has no timer hook, so the owner
// supplies the present as `now` (`yyyymmdd`), `nowTime` (`hhmm`) and `nowSecond` (0 to 59); the owner
// updates them from the framework clock (`tessera::time`), so a test drives it with a manual clock.
// The remaining time is whole seconds from a days-from-civil count (floor and multiply only: the code
// generator has no `%`; `countdown_math` proves it against `DateOnly`), never negative; at or past the
// target the cells read zero and the done label shows. Both dates are in the same zone: the owner
// converts (this component does no zone math).
//
// Accessibility: a polite `status` holds one sentence ("3 days 4 hours 12 minutes") that changes only
// when a shown unit changes, so by default (`announce="minute"`) a screen reader hears it at most once
// a minute even if `now` ticks every second; `announce="second"` adds seconds, `"off"` makes the
// region `aria-live="off"`. The four cells are `aria-hidden` (the sentence says the same). Reduced
// motion: the done state's one-shot fade is removed by the stylesheet. Parts: `tcd`, `tcd-cells`,
// `tcd-cell`, `tcd-num`, `tcd-unit`, `tcd-sr`, `tcd-done`, from `countdown.css`.

export type CountdownProps = {
  label: string;
  target: int;
  targetTime?: int;
  now: int;
  nowTime?: int;
  nowSecond?: int;
  units?: string[];
  doneLabel?: string;
  showSeconds?: boolean;
  announce?: string;
};

export function Countdown({
  label,
  target,
  targetTime = 0,
  now,
  nowTime = 0,
  nowSecond = 0,
  units = ["days", "hours", "minutes", "seconds"],
  doneLabel = "Time is up",
  showSeconds = true,
  announce = "minute",
}: CountdownProps) {
  const has = target > 0 && now > 0;
  const ty = toInt(floor(target / 10000));
  const tm = toInt(floor((target - 10000 * ty) / 100));
  const td = target - 10000 * ty - 100 * tm;
  const tay = tm <= 2 ? ty - 1 : ty;
  const tera = toInt(floor(tay / 400));
  const tyoe = tay - 400 * tera;
  const tmp = tm > 2 ? tm - 3 : tm + 9;
  const tdoy = toInt(floor((153 * tmp + 2) / 5)) + td - 1;
  const tdays = tera * 146097 + tyoe * 365 + toInt(floor(tyoe / 4)) - toInt(
    floor(tyoe / 100)
  ) + tdoy;
  const ny = toInt(floor(now / 10000));
  const nm = toInt(floor((now - 10000 * ny) / 100));
  const nd = now - 10000 * ny - 100 * nm;
  const nay = nm <= 2 ? ny - 1 : ny;
  const nera = toInt(floor(nay / 400));
  const nyoe = nay - 400 * nera;
  const nmp = nm > 2 ? nm - 3 : nm + 9;
  const ndoy = toInt(floor((153 * nmp + 2) / 5)) + nd - 1;
  const ndays = nera * 146097 + nyoe * 365 + toInt(floor(nyoe / 4)) - toInt(
    floor(nyoe / 100)
  ) + ndoy;
  const th = toInt(floor(targetTime / 100));
  const tmin = targetTime - 100 * th;
  const nh = toInt(floor(nowTime / 100));
  const nmin = nowTime - 100 * nh;
  const left = (tdays - ndays) * 86400 + th * 3600 + tmin * 60 - (
    nh * 3600 + nmin * 60 + clamp(nowSecond, 0, 59)
  );
  const rem = has && left > 0 ? left : 0;
  const done = has && left <= 0;
  const days = toInt(floor(rem / 86400));
  const hours = toInt(floor((rem - days * 86400) / 3600));
  const mins = toInt(floor((rem - days * 86400 - hours * 3600) / 60));
  const secs = rem - days * 86400 - hours * 3600 - mins * 60;
  return (
    <View role="group" aria-label={label} className={`tcd ${done ? "tcd-done" : "tcd-running"}`}>
      <View role="status" aria-live={announce === "off" ? "off" : "polite"} className="tcd-sr">
        {has && !done && (
          <View className="tcd-spoken">
            <Text>{days}</Text>
            {units.slice(0, 1).map((u) => <Text key={u}>{u}</Text>)}
            <Text>{hours}</Text>
            {units.slice(1, 2).map((u) => <Text key={u}>{u}</Text>)}
            <Text>{mins}</Text>
            {units.slice(2, 3).map((u) => <Text key={u}>{u}</Text>)}
            {announce === "second" && (
              <View className="tcd-spoken">
                <Text>{secs}</Text>
                {units.slice(3, 4).map((u) => <Text key={u}>{u}</Text>)}
              </View>
            )}
          </View>
        )}
        {done && <Text>{doneLabel}</Text>}
      </View>
      <View aria-hidden={true} className="tcd-cells">
        <View className="tcd-cell">
          <Text className="tcd-num">{has ? days : "--"}</Text>
          {units.slice(0, 1).map((u) => <Text key={u} className="tcd-unit">{u}</Text>)}
        </View>
        <View className="tcd-cell">
          <Text className="tcd-num">{has ? `${hours < 10 ? "0" : ""}${hours}` : "--"}</Text>
          {units.slice(1, 2).map((u) => <Text key={u} className="tcd-unit">{u}</Text>)}
        </View>
        <View className="tcd-cell">
          <Text className="tcd-num">{has ? `${mins < 10 ? "0" : ""}${mins}` : "--"}</Text>
          {units.slice(2, 3).map((u) => <Text key={u} className="tcd-unit">{u}</Text>)}
        </View>
        <View className="tcd-cell" style={{ display: showSeconds ? "flex" : "none" }}>
          <Text className="tcd-num">{has ? `${secs < 10 ? "0" : ""}${secs}` : "--"}</Text>
          {units.slice(3, 4).map((u) => <Text key={u} className="tcd-unit">{u}</Text>)}
        </View>
      </View>
      <View className="tcd-donebar" style={{ display: done ? "flex" : "none" }} aria-hidden={true}>
        <Text>{doneLabel}</Text>
      </View>
    </View>
  );
}
