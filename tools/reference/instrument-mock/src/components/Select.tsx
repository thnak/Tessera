// SPDX-License-Identifier: MIT

// A labelled native <select>. Parts: `tfield` (root), `tfield-label`, `tselect` (control frame),
// `tfield-control`, `tselect-chevron`, `tfield-hint`. Native keeps the platform list, typeahead and
// accessibility; the Tessera port would compose ListNavigation in a dropdown layer instead.
// Port note: `<select>`/`<option>` have no Tessera alias yet (#1132); the port renders the options as
// an always-visible `role="listbox"` of `role="option"` rows in the same recessed slot, and its
// callback carries the option index (a string-valued callback prop has no IR form yet, #1091).
import "./field.css";

export type SelectOption = { value: string; label: string };

export type SelectProps = {
  label: string;
  value: string;
  options: SelectOption[];
  onChange?: (index: int) => void;
  hint?: string;
  disabled?: boolean;
  compact?: boolean;
  hideLabel?: boolean;
};

export function Select({
  label,
  value,
  options,
  onChange,
  hint = "",
  disabled = false,
  compact = false,
  hideLabel = false,
}: SelectProps) {
  return (
    <div className={`tfield ${disabled ? "tfield-disabled" : ""}`}>
      <div className={hideLabel ? "visually-hidden" : "tfield-label m-micro"}>{label}</div>
      <div className={`tselect ${compact ? "tselect-compact" : ""}`}>
        <div
          className="tfield-control tselect-list"
          role="listbox"
          aria-label={label}
          aria-disabled={disabled}
        >
          {options.map((o, i) => (
            <div
              key={o.value}
              role="option"
              tabIndex={0}
              aria-label={o.label}
              aria-selected={o.value === value}
              className={`tselect-option ${o.value === value ? "tselect-option-on" : ""} ${disabled ? "tselect-option-disabled" : ""}`}
              onClick={() => {
                if (!disabled && onChange) {
                  onChange(i);
                }
              }}
              onKeyDown={(e) => {
                if ((e.key === " " || e.key === "Enter") && !disabled && onChange) {
                  onChange(i);
                }
              }}
            >
              {o.label}
            </div>
          ))}
        </div>
        <span className="tselect-chevron tselect-chevron-list" aria-hidden="true" />
      </div>
      {hint !== "" ? (
        <div className="tfield-note">
          <span>{hint}</span>
        </div>
      ) : null}
    </div>
  );
}
