// SPDX-License-Identifier: MIT

// `Timer`, the elapsed-time readout of the Instrument library (docs/specs/components/Timer.md):
// "MM:SS", or "HH:MM:SS" with `showHours`. It ticks itself through `useNow` (issue #1611): while
// `running` and `startedAt` is set (milliseconds on the app clock, the scale `useNow` returns,
// anchored to the Unix epoch by the composition root), it shows `elapsed` plus the whole seconds
// since `startedAt`, refreshed once a second on a timer deadline; paused (or without `startedAt`)
// it shows `elapsed` alone and arms nothing, so a static screen presents nothing. `elapsed` is
// whole seconds banked before `startedAt` (negative counts as 0), so an owner that pauses keeps
// the total there, and an owner that drives the clock itself just sets `elapsed`. Without
// `showHours` the minutes run past 59 ("75:00"). `running` also marks the state (`ttmr-running`
// / `ttmr-paused`). Arithmetic is floor and multiply only (the code generator has no `%`).
// Parts: `ttmr`, `ttmr-text`, `ttmr-hours`, `ttmr-minutes`, `ttmr-seconds` and `ttmr-sep`, from
// `timer.css`.
//
// Accessibility: a `group` named by `label` ("Elapsed") whose digits are read in order. It is NOT a live
// region: a per-second announcement would flood a screen reader, so a reader gets the value on demand. The
// digits use tabular figures so the width does not jitter each second.

export type TimerProps = {
  label: string;
  elapsed?: int;
  startedAt?: double;
  running?: boolean;
  showHours?: boolean;
};

export function Timer({
  label,
  elapsed = 0,
  startedAt = 0.0,
  running = false,
  showHours = false,
}: TimerProps) {
  const now = useNow(running && startedAt > 0 ? 1000 : 0);
  const ticking = running && startedAt > 0 && now > startedAt;
  const run = ticking ? toInt(floor((now - startedAt) / 1000)) : 0;
  const total = elapsed + run;
  const e = total > 0 ? total : 0;
  const totalMinutes = toInt(floor(e / 60));
  const hours = toInt(floor(totalMinutes / 60));
  const minutes = showHours ? totalMinutes - hours * 60 : totalMinutes;
  const seconds = e - totalMinutes * 60;
  return (
    <View
      role="group"
      aria-label={label}
      className={`ttmr ${running ? "ttmr-running" : "ttmr-paused"}`}
    >
      <View className="ttmr-text">
        <Text className="ttmr-hours" style={{ display: showHours ? "flex" : "none" }}>
          {`${hours < 10 ? "0" : ""}${hours}`}
        </Text>
        <Text className="ttmr-sep" style={{ display: showHours ? "flex" : "none" }}>:</Text>
        <Text className="ttmr-minutes">{`${minutes < 10 ? "0" : ""}${minutes}`}</Text>
        <Text className="ttmr-sep">:</Text>
        <Text className="ttmr-seconds">{`${seconds < 10 ? "0" : ""}${seconds}`}</Text>
      </View>
    </View>
  );
}
