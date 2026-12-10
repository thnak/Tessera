// SPDX-License-Identifier: MIT

// `PageControlDot`, one dot of a `PageControl` (PageControl.tsx). `n` is the page number and `total`
// the page count (both feed the accessible name); `current` fills the dot. `onSelect` fires on click,
// Enter and Space; the current dot never calls it. Parts: `tpc-dot`, `tpc-on`, `tpc-off`, from
// `page-control.css`. The painted dot is small, so the focusable box is the larger hit area
// (`tpc-dot`) and the visible dot is its child (`tpc-mark`).
//
// Accessibility: a focusable `button` named "<pageLabel> <n> of <total>" with `aria-current="page"`
// when current ("false" otherwise).

export type PageControlDotProps = {
  n: int;
  total: int;
  current?: boolean;
  pageLabel?: string;
  onSelect: () => void;
};

export function PageControlDot({
  n,
  total,
  current = false,
  pageLabel = "Page",
  onSelect,
}: PageControlDotProps) {
  return (
    <View
      role="button"
      tabIndex={0}
      aria-label={`${pageLabel} ${n} of ${total}`}
      aria-current={current ? "page" : "false"}
      className={`tpc-dot ${current ? "tpc-on" : "tpc-off"}`}
      onClick={() => !current && onSelect()}
    >
      <View className="tpc-mark" />
    </View>
  );
}
