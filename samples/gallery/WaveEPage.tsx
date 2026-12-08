// SPDX-License-Identifier: MIT

// The wave E gallery page: the creative date components (BannerCalendar captions, AgendaCalendar with event
// dots and an agenda, Countdown). The month banners are BannerSlide children with literal Image sources;
// the gallery has no image-asset pipeline yet, so this page shows the calendar with captions only.

import { BannerCalendar } from "./BannerCalendar";
import { AgendaCalendar } from "./AgendaCalendar";
import { Countdown } from "./Countdown";

export function WaveEPage() {
  const [ym, setYm] = useState<int>(202612);
  const [sel, setSel] = useState<int>(20261208);
  return (
    <View className="g-page">
      <Text className="g-title">Wave E creative date components</Text>
      <BannerCalendar
        label="Seasons"
        viewDate={20261201}
        today={20261208}
        onMonthChange={(k: int) => setYm(k)}
        bannerCaptions={[
          "Deep winter",
          "Late snow",
          "First blossom",
          "Spring green",
          "May light",
          "Midsummer",
          "High summer",
          "Golden hours",
          "Harvest",
          "Amber leaves",
          "First frost",
          "Snowfall",
        ]}
      />
      <AgendaCalendar
        label="Team calendar"
        controlled
        value={sel}
        today={20261208}
        viewDate={20261201}
        onChange={(k: int) => setSel(k)}
        eventDays={[20261208, 20261208, 20261215, 20261224]}
        eventKinds={[1, 3, 2, 4]}
        maxDots={3}
        agendaDays={[20261208, 20261208, 20261215, 20261224]}
        agendaLabels={["Design review", "Release cut", "Retro", "Holiday freeze"]}
        agendaKinds={[1, 3, 2, 4]}
      />
      <Countdown
        label="Launch"
        target={20261231}
        targetTime={1800}
        now={20261208}
        nowTime={1030}
        nowSecond={0}
      />
      <Countdown
        label="Done"
        target={20261208}
        targetTime={1000}
        now={20261208}
        nowTime={1030}
        doneLabel="Launched"
      />
    </View>
  );
}
