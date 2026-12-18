// SPDX-License-Identifier: MIT

// A two-channel level meter: segmented LED columns in an LCD well, signal colour below the warn
// threshold and warning colour above it (the reference's L/R output meter). Read-only; exposed as a
// meter with a text value. Parts: `tmeter`, `tmeter-well`, `tmeter-col`, `tmeter-fill`,
// `tmeter-hot`, `tmeter-labels`.
// Port note: the `col` helper returning `as CSSProperties` is inlined into two style literals (Tessera
// has no CSSProperties cast or object-returning helper); `Math.round` becomes the pure `round` call.
import "./meter.css";

export type MeterProps = {
  label: string;
  left: float;
  right: float;
  hot?: float;
};

export function Meter({ label, left, right, hot = 0.8 }: MeterProps) {
  const peak = round(Math.max(left, right) * 100);
  return (
    <div className="tmeter">
      <div
        className="tmeter-well m-well"
        role="meter"
        aria-label={label}
        aria-valuemin={0}
        aria-valuemax={100}
        aria-valuenow={peak}
      >
        <span
          className="tmeter-col"
          style={{ "--level": `${round(left * 100)}%`, "--hot": `${round(hot * 100)}%` }}
          aria-hidden="true"
        >
          <span className="tmeter-fill" />
        </span>
        <span
          className="tmeter-col"
          style={{ "--level": `${round(right * 100)}%`, "--hot": `${round(hot * 100)}%` }}
          aria-hidden="true"
        >
          <span className="tmeter-fill" />
        </span>
      </div>
      <div className="tmeter-labels m-micro" aria-hidden="true">
        <span>L</span>
        <span>R</span>
      </div>
    </div>
  );
}
