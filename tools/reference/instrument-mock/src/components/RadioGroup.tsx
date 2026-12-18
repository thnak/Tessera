// SPDX-License-Identifier: MIT

// A radio group: a fieldset with a legend and native radios sharing one name, so the browser gives
// one Tab stop and arrow-key selection (the RovingFocus primitive's contract). Parts: `tradio-group`,
// `tradio-legend`, then per option the checkbox frame with the `tcheck-radio` modifier.
// Port note: `<fieldset>`/`<legend>` have no Tessera alias and native radio inputs lower onto the
// library `Radio`; the group is a `role="radiogroup"` View with one `role="radio"` View per option.
// The callback carries the option index (a string-valued callback prop has no IR form yet, #1091).
import "./check.css";

export type RadioOption = { value: string; label: string; disabled?: boolean };

export type RadioGroupProps = {
  legend: string;
  value: string;
  options: RadioOption[];
  onChange: (index: int) => void;
  inline?: boolean;
};

export function RadioGroup({ legend, value, options, onChange, inline = false }: RadioGroupProps) {
  return (
    <div
      className={`tradio-group ${inline ? "tradio-inline" : ""}`}
      role="radiogroup"
      aria-label={legend}
    >
      <div className="tradio-legend m-micro">{legend}</div>
      {options.map((o, i) => (
        <div
          key={o.value}
          role="radio"
          tabIndex={0}
          aria-label={o.label}
          aria-checked={value === o.value ? "true" : "false"}
          aria-disabled={o.disabled === true}
          className={`tcheck tcheck-radio ${o.disabled === true ? "tcheck-disabled" : ""}`}
          onClick={() => {
            !(o.disabled === true) && onChange(i);
          }}
          onKeyDown={(e) => {
            (e.key === " " || e.key === "Enter") && !(o.disabled === true) && onChange(i);
          }}
        >
          <div className="tcheck-box" aria-hidden="true">
            <span className="tcheck-mark" />
          </div>
          <span className="tcheck-label">{o.label}</span>
        </div>
      ))}
    </div>
  );
}
