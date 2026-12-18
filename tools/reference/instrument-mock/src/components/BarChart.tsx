// SPDX-License-Identifier: MIT

// A column chart on an LCD screen, from plain boxes (no SVG, no canvas), so it maps onto Tessera views
// one to one. Bars over a limit glow in the warning signal and carry a bright cap, so the state is not
// colour-only. Parts: `tchart`, `tchart-screen` (the WELL), `tchart-axis-y`, `tchart-tick`,
// `tchart-plot`, `tchart-grid`, `tchart-limit`, `tchart-bar` (`tchart-bar-over`), `tchart-axis-x`,
// `tchart-legend`.
// Port notes: numeric `number` becomes `float`; the top-level tick list is spelled out (top-level
// constants do not resolve in values yet); `Math.round` becomes the pure `round`; optional `limit`
// uses a 0 sentinel; `figcaption`/key/label wrappers that hold a span plus dynamic text become View
// `div`s.
import "./chart.css";

export type BarChartProps = {
  label: string;
  values: float[];
  xLabels: string[];
  max: float;
  limit?: float;
  unit: string;
};

export function BarChart({ label, values, xLabels, max, limit = 0, unit }: BarChartProps) {
  const peak = Math.max(...values);
  const summary =
    `${label}: ${values.length} samples, peak ${peak} ${unit}` +
    (limit > 0 ? `, ${values.filter((v) => v > limit).length} over the ${limit} ${unit} limit` : "");
  return (
    <figure className="tchart">
      <div className="tchart-screen m-well">
        <div className="tchart-body" role="img" aria-label={summary}>
          <div className="tchart-axis-y mono" aria-hidden="true">
            <span className="tchart-tick">{round(max)}</span>
            <span className="tchart-tick">{round(max * 0.75)}</span>
            <span className="tchart-tick">{round(max * 0.5)}</span>
            <span className="tchart-tick">{round(max * 0.25)}</span>
            <span className="tchart-tick">{round(max * 0)}</span>
          </div>
          <div className="tchart-plot">
            <span className="tchart-grid" style={{ bottom: "100%" }} />
            <span className="tchart-grid" style={{ bottom: "75%" }} />
            <span className="tchart-grid" style={{ bottom: "50%" }} />
            <span className="tchart-grid" style={{ bottom: "25%" }} />
            <span className="tchart-grid" style={{ bottom: "0%" }} />
            {limit > 0 ? (
              <div className="tchart-limit" style={{ bottom: `${(limit / max) * 100}%` }}>
                <span className="tchart-limit-text mono m-glow-warn">LIMIT {limit}</span>
              </div>
            ) : null}
            <div className="tchart-bars">
              {values.map((v, i) => (
                <span
                  key={i}
                  className={`tchart-bar ${limit > 0 && v > limit ? "tchart-bar-over" : ""}`}
                  style={{ height: `${(v / max) * 100}%` }}
                />
              ))}
            </div>
          </div>
        </div>
        <div className="tchart-axis-x m-micro" aria-hidden="true">
          {xLabels.map((l, i) => (
            <span key={i} className="tchart-xlabel">
              {l}
            </span>
          ))}
        </div>
      </div>
      <div className="tchart-legend m-micro">
        <div className="tchart-key">
          <span className="m-led m-led-on" aria-hidden="true" />
          <span>{unit}</span>
        </div>
        {limit > 0 ? (
          <div className="tchart-key">
            <span className="m-led m-led-warn" aria-hidden="true" />
            <span>over limit</span>
          </div>
        ) : null}
      </div>
    </figure>
  );
}
