// SPDX-License-Identifier: MIT

// `CalendarPresets`, a list of one-press date shortcuts ("Today", "Next week") for a `DatePicker` or
// a range picker (docs/specs/components/Calendar.md section "Presets"). `presetLabels` names each
// preset and `presetDays` holds its date key `yyyymmdd` at the same position (the app computes the
// keys from its clock; there is none in a component). `orientation` is `"list"` (a vertical list, for
// the inline-start side of a calendar) or `"row"` (a wrapping horizontal row, for below it). The
// group is a `focusGroup="both"` (one Tab stop, arrows rove). A preset whose day is out of `min`/`max` is
// disabled; the one equal to `value` is pressed. `onSelect(day)` carries the key. Parts:
// `tcal-presets`, `tcal-presets-list`, `tcal-presets-row`, plus CalendarPresetItem's.

import { CalendarPresetItem } from "./CalendarPresetItem";

export type CalendarPresetsProps = {
  label: string;
  presetLabels: string[];
  presetDays: int[];
  orientation?: string;
  value?: int;
  min?: int;
  max?: int;
  onSelect?: (day: int) => void;
};

export function CalendarPresets({
  label,
  presetLabels,
  presetDays,
  orientation = "list",
  value = 0,
  min = 0,
  max = 0,
  onSelect,
}: CalendarPresetsProps) {
  return (
    <View
      role="group"
      aria-label={label}
      focusGroup="both"
      className={`tcal-presets ${orientation === "row" ? "tcal-presets-row" : "tcal-presets-list"}`}
    >
      {presetLabels.map((text, i) => (
        <CalendarPresetItem
          key={text}
          text={text}
          days={presetDays}
          index={i}
          value={value}
          min={min}
          max={max}
          onSelect={(d: int) => onSelect(d)}
        />
      ))}
    </View>
  );
}
