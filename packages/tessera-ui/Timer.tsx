// SPDX-License-Identifier: MIT

// `Timer`, the elapsed-time readout of the Instrument library (docs/specs/components/Timer.md): "MM:SS", or
// "HH:MM:SS" with `showHours`. A component has no clock and the subset has no timer hook (ADR-090:
// `setTimeout`/`setInterval` have no lowering), so the owner supplies `elapsed` (whole seconds, negative
// counts as 0) from the framework clock (`tessera::time`), and a test drives it with a manual clock, as
// for `Countdown`. Without `showHours` the minutes run past 59 ("75:00"). `running` only marks the state
// (`ttmr-running` / `ttmr-paused`); the owner decides whether `elapsed` advances. Arithmetic is floor and
// multiply only (the code generator has no `%`). Parts: `ttmr`, `ttmr-text`, `ttmr-hours`,
// `ttmr-minutes`, `ttmr-seconds` and `ttmr-sep`, from `timer.css`.
//
// Accessibility: a `group` named by `label` ("Elapsed") whose digits are read in order. It is NOT a live
// region: a per-second announcement would flood a screen reader, so a reader gets the value on demand. The
// digits use tabular figures so the width does not jitter each second.

export type TimerProps = { label: string; elapsed: int; running?: boolean; showHours?: boolean };

export function Timer({ label, elapsed, running = false, showHours = false }: TimerProps) {
  const e = elapsed > 0 ? elapsed : 0;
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
