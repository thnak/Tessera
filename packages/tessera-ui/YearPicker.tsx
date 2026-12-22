// SPDX-License-Identifier: MIT

// `YearPicker`, a decade grid of years of the Instrument library
// (docs/specs/components/YearPicker.md). A year is an `int` `yyyy`, `0` meaning none. The grid shows
// twelve years: the decade of the shown year (2020 to 2029) plus the year before and the one after
// (dimmed, still pickable), so a boundary year is never a dead end. The header buttons step a decade
// and stop where `min`/`max` (years, 0 = unbounded) leave nothing more to show; years outside the range
// are disabled. `today` is passed in by the app (no clock in a component) and only marks the cell.
// The shown decade starts at `viewYear`, else the value, `defaultValue`, `today`, else 1970.
//
// State: uncontrolled from `defaultValue`, or `controlled` with `value`; `onChange(year)` fires
// only when the pick changes, `onPick(year)` on every pick (a popup closes on it). `disabled`
// blocks picking and keeps the decade buttons. Keyboard: the grid is a `focusGroup="both"` (one Tab
// stop, arrows rove and wrap, Home/End jump), Enter and Space pick, PageUp/PageDown change the
// decade. Rows are the `YearPickerRow` component (one list level per template). Parts: `typ`,
// `typ-head`, `typ-nav`, `typ-title`, `typ-grid`, plus the row's and the cell's.

import { KeyEvent, useState } from "tessera";
import { YearPickerRow } from "./YearPickerRow";

export type YearPickerProps = {
  label: string;
  value?: int;
  defaultValue?: int;
  controlled?: boolean;
  today?: int;
  viewYear?: int;
  min?: int;
  max?: int;
  prevLabel?: string;
  nextLabel?: string;
  disabled?: boolean;
  onChange?: (value: int) => void;
  onPick?: (value: int) => void;
};

export function YearPicker({
  label,
  value = 0,
  defaultValue = 0,
  controlled = false,
  today = 0,
  viewYear = 0,
  min = 0,
  max = 0,
  prevLabel = "Previous decade",
  nextLabel = "Next decade",
  disabled = false,
  onChange,
  onPick,
}: YearPickerProps) {
  const seed = viewYear > 0 ? viewYear : value > 0 ? value : defaultValue > 0 ? defaultValue : today > 0 ? today : 1970;
  const [dec, setDec] = useState<int>(10 * toInt(floor(seed / 10)));
  const [own, setOwn] = useState<int>(defaultValue);
  const [rows, setRows] = useState<int[]>([0, 1, 2, 3]);
  const current = controlled ? value : own;
  const prevOff = min > 0 && dec <= min;
  const nextOff = max > 0 && dec + 10 > max;
  return (
    <View role="group" aria-label={label} className="typ">
      <View className="typ-head">
        <View
          role="button"
          tabIndex={0}
          aria-label={prevLabel}
          aria-disabled={prevOff}
          className={`typ-nav ${prevOff ? "typ-nav-disabled" : "typ-nav-enabled"}`}
          onClick={() => !prevOff && setDec(dec - 10)}
        >
          <Text aria-hidden={true}>‹</Text>
        </View>
        <View role="status" aria-live="polite" className="typ-title">
          <Text>{`${dec} – ${dec + 9}`}</Text>
        </View>
        <View
          role="button"
          tabIndex={0}
          aria-label={nextLabel}
          aria-disabled={nextOff}
          className={`typ-nav ${nextOff ? "typ-nav-disabled" : "typ-nav-enabled"}`}
          onClick={() => !nextOff && setDec(dec + 10)}
        >
          <Text aria-hidden={true}>›</Text>
        </View>
      </View>
      <View
        role="grid"
        aria-label={label}
        focusGroup="both"
        windowing="off"
        className="typ-grid"
        onKeyDown={(e: KeyEvent) => {
          (e.key === "PageUp" || e.key === "PageDown") && e.preventDefault();
          e.key === "PageUp" && !prevOff && setDec(dec - 10);
          e.key === "PageDown" && !nextOff && setDec(dec + 10);
        }}
      >
        {rows.map((row) => (
          <YearPickerRow
            key={row}
            row={row}
            start={dec - 1}
            dec={dec}
            value={current}
            today={today}
            min={min}
            max={max}
            disabled={disabled}
            onSelect={(k: int) => {
              !disabled && k !== current && onChange(k);
              !disabled && setOwn(k);
              !disabled && onPick(k);
            }}
          />
        ))}
      </View>
    </View>
  );
}
