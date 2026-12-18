// SPDX-License-Identifier: MIT

// A segmented selector: one choice from a few, as a recessed tray with the chosen segment raised and
// its LED lit (the reference's LOG/709 switch). Radio semantics: role=radiogroup, one Tab stop,
// arrows move and select (RovingFocus). `inverse` draws it for the dark band. Parts: `tseg`,
// `tseg-option` (`tseg-option-on`), `tseg-led`.
// Port note: the browser `querySelectorAll(...).focus()` roving focus is dropped (no DOM query in the
// subset); arrows still select the next segment, and every option is a focused button. The callback
// carries the option index (string-valued callback props have no IR form yet, #1091); `title` is kept
// on the option type but not rendered (HTML `title` is not a V1 attribute).
import "./segmented.css";

export type SegmentedOption = { value: string; label: string; title?: string };

export type SegmentedProps = {
  label: string;
  value: string;
  options: SegmentedOption[];
  onChange: (index: int) => void;
  inverse?: boolean;
  vertical?: boolean;
};

export function Segmented({
  label,
  value,
  options,
  onChange,
  inverse = false,
  vertical = false,
}: SegmentedProps) {
  return (
    <div
      className={`tseg ${inverse ? "tseg-inverse m-well" : "m-recess"} ${vertical ? "tseg-vertical" : ""}`}
      role="radiogroup"
      aria-label={label}
    >
      {options.map((o, i) => (
        <button
          key={o.value}
          type="button"
          role="radio"
          aria-checked={o.value === value ? "true" : "false"}
          aria-label={o.label}
          className={`tseg-option ${o.value === value ? "tseg-option-on" : ""}`}
          onClick={() => onChange(i)}
          onKeyDown={(e) => {
            const last = options.length - 1;
            const next =
              e.key === "ArrowRight"
                ? (vertical ? -1 : i === last ? 0 : i + 1)
                : e.key === "ArrowLeft"
                  ? (vertical ? -1 : i === 0 ? last : i - 1)
                  : e.key === "ArrowDown"
                    ? (vertical ? (i === last ? 0 : i + 1) : -1)
                    : e.key === "ArrowUp"
                      ? (vertical ? (i === 0 ? last : i - 1) : -1)
                      : -1;
            if (next >= 0) {
              e.preventDefault();
              onChange(next);
            }
          }}
        >
          <span className={`m-led ${o.value === value ? "m-led-on" : ""}`} aria-hidden="true" />
          {o.label}
        </button>
      ))}
    </div>
  );
}
