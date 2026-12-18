// SPDX-License-Identifier: MIT

// A horizontal slider with the Slider primitive's keyboard contract (arrows +-step, PageUp/Down
// +-10 steps, Home/End, clamped). Parts: `tslider` (root), `tslider-header`, `tslider-label`,
// `tslider-value` (mono readout), `tslider-control` (the focusable role=slider), `tslider-track`,
// `tslider-fill`, `tslider-thumb`.
// Port note: pointer drag used `getBoundingClientRect`, `clientX` and `setPointerCapture` (no DOM or
// browser globals in the subset); the keyboard contract is kept and the drag is dropped as a
// documented conservative substitution (the library `Range`/`Slider` primitive now uses
// `onPointerDown`/`onPointerMove` with node-local `e.x` and `e.width`). Values are `int` like the
// library `Range`.
import "./slider.css";

export type SliderProps = {
  label: string;
  value: int;
  onChange?: (value: int) => void;
  min?: int;
  max?: int;
  step?: int;
  unit?: string;
  disabled?: boolean;
};

export function Slider({
  label,
  value,
  onChange,
  min = 0,
  max = 100,
  step = 1,
  unit = "",
  disabled = false,
}: SliderProps) {
  // A float literal keeps the percentage a float: both value and bounds are int (the library
  // Range uses int), and `int / int` would truncate the thumb to 0% or 100%.
  const percent = ((value - min) * 100.0) / (max - min);
  return (
    <div className={`tslider ${disabled ? "tslider-disabled" : ""}`}>
      <div className="tslider-header">
        <span className="tslider-label m-micro">{label}</span>
        <span className="tslider-value m-well m-glow mono">{`${value}${unit}`}</span>
      </div>
      <div
        className="tslider-control"
        role="slider"
        tabIndex={0}
        aria-label={label}
        aria-valuenow={value}
        aria-valuemin={min}
        aria-valuemax={max}
        aria-disabled={disabled}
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
          if (next !== value) {
            e.preventDefault();
            if (!disabled && onChange) {
              onChange(next);
            }
          }
        }}
      >
        <span className="tslider-track m-well">
          <span className="tslider-fill" style={{ width: `${percent}%` }} />
          <span className="tslider-thumb" style={{ left: `${percent}%` }} />
        </span>
      </div>
    </div>
  );
}
