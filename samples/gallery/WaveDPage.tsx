// SPDX-License-Identifier: MIT

// The wave D gallery page: the date family (Calendar with week numbers, marks and two months, DatePicker
// with typing, clearing and presets, DateRangePicker, TimePicker, DateTimePicker, MonthPicker, YearPicker,
// WeekStrip and HeatmapCalendar). The page holds only state; the dates travel as yyyymmdd integers.

import { Button } from "./Button";
import { Calendar } from "./Calendar";
import { DatePicker } from "./DatePicker";
import { DateRangePicker } from "./DateRangePicker";
import { RangeCalendar } from "./RangeCalendar";
import { TimePicker } from "./TimePicker";
import { DateTimePicker } from "./DateTimePicker";
import { MonthPicker } from "./MonthPicker";
import { YearPicker } from "./YearPicker";
import { WeekStrip } from "./WeekStrip";
import { HeatmapCalendar } from "./HeatmapCalendar";

export function WaveDPage() {
  const [d, setD] = useState<int>(20261208);
  const [s, setS] = useState<int>(20261208);
  const [e, setE] = useState<int>(20261212);
  const [t, setT] = useState<int>(1430);
  const [ym, setYm] = useState<int>(202612);
  const [yr, setYr] = useState<int>(2026);
  const [wd, setWd] = useState<int>(20261208);
  return (
    <View className="g-page">
      <Text className="g-title">Wave D date components</Text>
      <Calendar
        label="Week numbers"
        showWeekNumbers
        today={20261208}
        markedDays={[20261203, 20261215, 20261224]}
        disabledDays={[20261210]}
      />
      <Calendar label="Two months" months={2} today={20261208} />
      <DatePicker
        label="Typed"
        typeable
        clearable
        today={20261208}
        min={20261201}
        max={20271231}
        defaultValue={20261208}
      />
      <DatePicker
        label="With presets"
        clearable
        today={20261208}
        presetsPlacement="both"
        presetLabels={["Today", "Tomorrow", "In a week"]}
        presetDays={[20261208, 20261209, 20261215]}
        onChange={(k: int) => setD(k)}
      />
      <DateRangePicker
        label="Stay"
        controlled
        start={s}
        end={e}
        today={20261208}
        min={20261201}
        minDays={2}
        maxDays={14}
        onStartChange={(k: int) => setS(k)}
        onEndChange={(k: int) => setE(k)}
      />
      <RangeCalendar
        label="Booking"
        months={2}
        defaultStart={20261215}
        defaultEnd={20261220}
        today={20261208}
      />
      <TimePicker label="Start time" controlled value={t} step={5} onChange={(k: int) => setT(k)} />
      <TimePicker label="Opening" embedded min={900} max={1730} step={15} defaultValue={930} />
      <DateTimePicker
        label="Meeting"
        zone="Europe/Paris"
        today={20261208}
        now={915}
        defaultDate={0}
      />
      <MonthPicker
        label="Pick a month"
        controlled
        value={ym}
        today={202612}
        min={202601}
        max={202712}
        onChange={(k: int) => setYm(k)}
      />
      <YearPicker
        label="Pick a year"
        controlled
        value={yr}
        today={2026}
        min={1990}
        max={2035}
        onChange={(k: int) => setYr(k)}
      />
      <WeekStrip
        label="Pick a day"
        controlled
        value={wd}
        today={20261208}
        onChange={(k: int) => setWd(k)}
      />
      <HeatmapCalendar
        label="Activity"
        start={20260105}
        levels={[
          0,
          1,
          2,
          4,
          3,
          0,
          0,
          1,
          1,
          2,
          2,
          3,
          4,
          4,
          0,
          0,
          0,
          1,
          0,
          0,
          2,
          3,
          3,
          4,
          4,
          2,
          1,
          0,
          1,
          0,
          1,
          0,
          2,
          0,
          3,
        ]}
      />
    </View>
  );
}
