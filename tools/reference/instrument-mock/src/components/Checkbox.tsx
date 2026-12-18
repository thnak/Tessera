// SPDX-License-Identifier: MIT

// A checkbox. Parts: `tcheck-box` (with the `tcheck-mark` tick) and `tcheck-label`. The same frame
// draws the radio dot (`tcheck-radio`).
// Port note: the native checkbox input lowers onto the library `Checkbox` (needs its import), so the
// port draws the same frame as a focusable `role="checkbox"` View with aria-checked and click/Space
// activation; check.css keys the checked state off `aria-checked`.
import "./check.css";

export type CheckboxProps = {
  label: string;
  checked: boolean;
  onChange: (checked: boolean) => void;
  disabled?: boolean;
  description?: string;
};

export function Checkbox({
  label,
  checked,
  onChange,
  disabled = false,
  description = "",
}: CheckboxProps) {
  return (
    <div
      role="checkbox"
      tabIndex={0}
      aria-label={label}
      aria-checked={checked ? "true" : "false"}
      aria-disabled={disabled}
      className={`tcheck ${disabled ? "tcheck-disabled" : ""}`}
      onClick={() => {
        !disabled && onChange(!checked);
      }}
      onKeyDown={(e) => {
        (e.key === " " || e.key === "Enter") && !disabled && onChange(!checked);
      }}
    >
      <div className="tcheck-box" aria-hidden="true">
        <span className="tcheck-mark" />
      </div>
      <div className="tcheck-text">
        <span className="tcheck-label">{label}</span>
        {description !== "" ? <span className="tcheck-description">{description}</span> : null}
      </div>
    </div>
  );
}
