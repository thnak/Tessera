// SPDX-License-Identifier: MIT

// The wave E gallery page: the creative date components (BannerCalendar captions, AgendaCalendar with event
// dots and an agenda, Countdown). The month banners are BannerSlide children with literal Image sources from
// the sample's own pictures (assets/images.manifest).

import { BannerCalendar } from "./BannerCalendar";
import { BannerSlide } from "./BannerSlide";
import { AgendaCalendar } from "./AgendaCalendar";
import { Countdown } from "./Countdown";

export function WaveEPage() {
  const [sel, setSel] = useState<int>(20261208);
  const [view, setView] = useState<int>(202612);
  return (
    <View className="g-page">
      <Text className="g-title">Wave E creative date components</Text>
      <BannerCalendar
        label="Seasons"
        viewDate={20261201}
        today={20261208}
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
        onMonthChange={(ym: int) => setView(ym)}
      >
        <BannerSlide month={1} view={view}>
          <Image src="assets/banners/banner-01.png" alt="" />
        </BannerSlide>
        <BannerSlide month={2} view={view}>
          <Image src="assets/banners/banner-02.png" alt="" />
        </BannerSlide>
        <BannerSlide month={3} view={view}>
          <Image src="assets/banners/banner-03.png" alt="" />
        </BannerSlide>
        <BannerSlide month={4} view={view}>
          <Image src="assets/banners/banner-04.png" alt="" />
        </BannerSlide>
        <BannerSlide month={5} view={view}>
          <Image src="assets/banners/banner-05.png" alt="" />
        </BannerSlide>
        <BannerSlide month={6} view={view}>
          <Image src="assets/banners/banner-06.png" alt="" />
        </BannerSlide>
        <BannerSlide month={7} view={view}>
          <Image src="assets/banners/banner-07.png" alt="" />
        </BannerSlide>
        <BannerSlide month={8} view={view}>
          <Image src="assets/banners/banner-08.png" alt="" />
        </BannerSlide>
        <BannerSlide month={9} view={view}>
          <Image src="assets/banners/banner-09.png" alt="" />
        </BannerSlide>
        <BannerSlide month={10} view={view}>
          <Image src="assets/banners/banner-10.png" alt="" />
        </BannerSlide>
        <BannerSlide month={11} view={view}>
          <Image src="assets/banners/banner-11.png" alt="" />
        </BannerSlide>
        <BannerSlide month={12} view={view}>
          <Image src="assets/banners/banner-12.png" alt="" />
        </BannerSlide>
      </BannerCalendar>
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
