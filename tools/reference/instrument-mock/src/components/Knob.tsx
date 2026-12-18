// SPDX-License-Identifier: MIT

// A rotary control with the Slider primitive's contract (role=slider; arrows +-step, PageUp/Down
// +-10 steps, Home/End, clamped) plus vertical pointer drag. 270 degrees of travel from 7:30 to 4:30.
// `lg` is the reference's light knurled knob with a tick ring and glowing arc; `sm` is the dark macro
// knob with a segmented arc and a centre LED, for the inverse band. Geometry reaches CSS only as two
// custom properties (--deg, --rot); every drawing technique lives in knob.css.
// Parts: `tknob` (root), `tknob-dial` (focusable), `tknob-ticks`, `tknob-ticks-on`, `tknob-arc`,
// `tknob-knurl`, `tknob-cap`, `tknob-pointer`, `tknob-led`, `tknob-min`, `tknob-max`,
// `tknob-caption`, `tknob-label`, `tknob-value`.
// Port notes: pointer drag used `setPointerCapture` and `clientY` (no DOM/browser globals) and is
// dropped; keyboard stepping is kept (the optional `onChange` lets macro knobs render static). The
// `format` callback prop returned a string (not an IR callback form) and is replaced by integer
// `precision` and `unit` props. The two `<>` branches are wrapper `div`s (Tessera conditional
// branches take one element); knob.css matches descendant spans.
import "./knob.css";

export type KnobProps = {
  label: string;
  value: float;
  onChange?: (value: float) => void;
  min?: float;
  max?: float;
  step?: float;
  size?: "lg" | "sm";
  precision?: int;
  unit?: string;
  ends?: [string, string];
};

export function Knob({
  label,
  value,
  onChange,
  min = 0,
  max = 100,
  step = 1,
  size = "lg",
  precision = 0,
  unit = "",
  ends = ["MIN", "MAX"],
}: KnobProps) {
  const fraction = (value - min) / (max - min);
  return (
    <div
      className={`tknob tknob-${size}`}
      style={{ "--deg": `${fraction * 270}deg`, "--rot": `${fraction * 270 - 135}deg` }}
    >
      <div
        className="tknob-dial"
        role="slider"
        tabIndex={0}
        aria-label={label}
        aria-valuenow={value}
        aria-valuemin={min}
        aria-valuemax={max}
        onKeyDown={(e) => {
          const next =
            e.key === "ArrowRight" || e.key === "ArrowUp"
              ? Math.min(max, value + step)
              : e.key === "ArrowLeft" || e.key === "ArrowDown"
                ? Math.max(min, value - step)
                : e.key === "PageUp"
                  ? Math.min(max, value + step * 10)
                  : e.key === "PageDown"
                    ? Math.max(min, value - step * 10)
                    : e.key === "Home"
                      ? min
                      : e.key === "End"
                        ? max
                        : value;
          if (e.key === "ArrowRight" || e.key === "ArrowUp" || e.key === "ArrowLeft" || e.key === "ArrowDown" || e.key === "PageUp" || e.key === "PageDown" || e.key === "Home" || e.key === "End") {
            e.preventDefault();
            if (onChange) {
              onChange(next);
            }
          }
        }}
      >
        {size === "lg" ? (
          <div>
            <span className="tknob-ticks" aria-hidden="true" />
            <span className="tknob-ticks-on" aria-hidden="true" />
            <span className="tknob-arc-glow" aria-hidden="true">
              <span className="tknob-arc" />
            </span>
            <span className="tknob-knurl" aria-hidden="true" />
            <span className="tknob-cap" aria-hidden="true" />
            <span className="tknob-pointer" aria-hidden="true" />
            <span className="tknob-min" aria-hidden="true">{ends[0]}</span>
            <span className="tknob-max" aria-hidden="true">{ends[1]}</span>
          </div>
        ) : (
          <div>
            <span className="tknob-arc-glow" aria-hidden="true">
              <span className="tknob-arc" />
            </span>
            <span className="tknob-cap" aria-hidden="true" />
            <span className="tknob-knurl" aria-hidden="true" />
            <span className="tknob-led" aria-hidden="true" />
            <span className="tknob-pointer" aria-hidden="true" />
          </div>
        )}
      </div>
      <div className="tknob-caption">
        <span className="tknob-label">{label}</span>
        <span className={`tknob-value mono ${size === "lg" ? "m-well m-glow" : ""}`}>
          {`${value.toFixed(precision)}${unit}`}
        </span>
      </div>
    </div>
  );
}
