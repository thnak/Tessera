// SPDX-License-Identifier: MIT

// `BannerSlide`, one month's banner of a `BannerCalendar` (BannerCalendar.tsx,
// docs/specs/components/BannerCalendar.md). The owner writes twelve of them as the calendar's children,
// each wrapping an `Image` (whose `src` must be a literal: the subset has no dynamic image source), with
// `month` 1 to 12 and `view` the `yyyymm` the calendar reports through `onMonthChange`. Only the slide
// of the shown month is displayed (the others are `display: none`: laid out and painted by nothing, so an
// image should decode only when shown (unverified); the slot cannot be gated with `&&`); the fade and rise of the
// incoming one is the stage's animation (BannerCalendar.tsx). Parts: `tbnc-slide`.

export type BannerSlideProps = { month: int; view: int; children: Children };

export function BannerSlide({ month, view, children }: BannerSlideProps) {
  const shown = view - 100 * toInt(floor(view / 100)) === month;
  return (
    <View className="tbnc-slide" style={{ display: shown ? "flex" : "none" }}>{children}</View>
  );
}
