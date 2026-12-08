// SPDX-License-Identifier: MIT

// `CalendarPresetItem`, one preset button of `CalendarPresets` (CalendarPresets.tsx,
// docs/specs/components/Calendar.md section "Presets"). The two parallel lists `presetLabels` and
// `presetDays` cannot be indexed in the subset, so the item takes the whole `days` list and its
// `index` and shows the one-element `days.slice(index, index + 1)`; the button is built from that
// element so its press handler can name the day. A day outside `min`/`max` is `aria-disabled` and
// never calls `onSelect`; the day equal to `value` is `aria-pressed`. Parts: `tcal-preset`,
// `tcal-preset-<state>`.

export type CalendarPresetItemProps = {
  text: string;
  days: int[];
  index: int;
  value: int;
  min: int;
  max: int;
  onSelect: (day: int) => void;
};

export function CalendarPresetItem({
  text,
  days,
  index,
  value,
  min,
  max,
  onSelect,
}: CalendarPresetItemProps) {
  return (
    <View className="tcal-preset-slot">
      {days.slice(index, index + 1).map((day) => (
        <View
          key={day}
          role="button"
          tabIndex={0}
          aria-pressed={day === value}
          aria-disabled={(min > 0 && day < min) || (max > 0 && day > max)}
          className={`tcal-preset ${day === value ? "tcal-preset-on" : "tcal-preset-off"} ${(min > 0 && day < min) || (max > 0 && day > max) ? "tcal-preset-disabled" : "tcal-preset-enabled"}`}
          onClick={() => !((min > 0 && day < min) || (max > 0 && day > max)) && onSelect(day)}
        >
          <Text>{text}</Text>
        </View>
      ))}
    </View>
  );
}
