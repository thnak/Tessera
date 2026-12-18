// SPDX-License-Identifier: MIT

// A key figure on an LCD (the WELL recipe). Parts: `tstat` (root), `tstat-label` (micro),
// `tstat-value` (mono, tabular, glowing), `tstat-unit`, `tstat-delta` (`tstat-delta-good|bad|flat`,
// an LED plus an arrow glyph so the trend is not colour-only), `tstat-meter` + `tstat-meter-fill`
// (a segmented LED bar, 0..1).
// Port note: the top-level `arrows` map becomes an inline ternary and the optional `meter` uses a
// 0 sentinel (Tessera has no `undefined` value and top-level object constants do not lower yet).
import "./stat.css";

export type Trend = "up" | "down" | "flat";

export type StatTileProps = {
  label: string;
  value: string;
  unit?: string;
  delta?: string;
  trend?: "up" | "down" | "flat";
  // Whether "up" is good (throughput) or bad (latency, errors): picks the LED colour.
  upIsGood?: boolean;
  meter?: float;
};

export function StatTile({
  label,
  value,
  unit = "",
  delta = "",
  trend = "flat",
  upIsGood = true,
  meter = 0,
}: StatTileProps) {
  const good = trend === "flat" ? "flat" : (trend === "up") === upIsGood ? "good" : "bad";
  const led = good === "good" ? "m-led-ok" : good === "bad" ? "m-led-warn" : "";
  return (
    <div className="tstat m-well">
      <div className="tstat-label m-micro">{label}</div>
      <div className="tstat-figure">
        <div className="tstat-value mono m-glow">{value}</div>
        {unit !== "" ? <div className="tstat-unit mono">{unit}</div> : null}
      </div>
      {delta !== "" ? (
        <div className={`tstat-delta tstat-delta-${good} mono`}>
          <span className={`m-led ${led}`} aria-hidden="true" />
          <span aria-hidden="true">{trend === "up" ? "▲" : trend === "down" ? "▼" : "▬"}</span>
          <span>{delta}</span>
        </div>
      ) : null}
      {meter > 0 ? (
        <div className="tstat-meter" aria-hidden="true">
          <div className="tstat-meter-fill" style={{ width: `${round(meter * 100)}%` }} />
        </div>
      ) : null}
    </div>
  );
}
