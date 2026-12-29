// SPDX-License-Identifier: MIT

// `PullToRefresh`, a vertical scroll that refreshes when pulled down from its top
// (docs/specs/components/PullToRefresh.md). A touch or pen drag that starts at offset 0 moves the
// content down with resistance; releasing past `threshold` px calls `onRefresh`. A mouse never
// pulls, and a drag up scrolls as usual. The caller owns `refreshing`: the indicator stays open
// while it is true. The "Refresh" button is the path without a gesture (keyboard, mouse, switch and
// screen reader; WCAG 2.5.7). Parts: `tptr`, `tptr-bar`, `tptr-button`, `tptr-indicator`, `items`,
// from `pull-to-refresh.css`.
//
// Accessibility: a `group` named by the required `label`, `aria-busy` while refreshing; the
// indicator is a polite `status` whose text follows the gesture; the button is named `refreshLabel`
// and is disabled while refreshing.

import { Children, GestureEvent, ScrollEvent, useState } from "tessera";
import { Spinner } from "./Spinner";

export type PullToRefreshProps = {
  label: string;
  onRefresh: () => void;
  refreshing?: boolean;
  threshold?: double;
  pullLabel?: string;
  releaseLabel?: string;
  refreshingLabel?: string;
  refreshLabel?: string;
  children: Children;
};

export function PullToRefresh({
  label,
  onRefresh,
  refreshing = false,
  threshold = 64.0,
  pullLabel = "Pull to refresh",
  releaseLabel = "Release to refresh",
  refreshingLabel = "Refreshing",
  refreshLabel = "Refresh",
  children,
}: PullToRefreshProps) {
  const [offset, setOffset] = useState<double>(0.0);
  const [armed, setArmed] = useState<bool>(false);
  const [startY, setStartY] = useState<double>(0.0);
  const [pull, setPull] = useState<double>(0.0);
  const height: double = refreshing ? threshold : pull;
  const drag = (e: GestureEvent) => {
    if (e.phase === "began") {
      const can: bool = e.pointerKind !== "mouse" && offset <= 0.0 && !refreshing;
      setArmed(can);
      setStartY(e.y);
    } else if (e.phase === "changed" && armed) {
      // Half the finger's travel, capped at twice the threshold.
      const next: double = clamp((e.y - startY) * 0.5, 0.0, threshold * 2.0);
      if (next > 0.0) {
        e.preventDefault();
      }
      setPull(next);
    } else if (e.phase === "ended" || e.phase === "canceled") {
      if (armed && e.phase === "ended" && pull >= threshold) {
        onRefresh();
      }
      setArmed(false);
      setPull(0.0);
    }
  };
  return (
    <View role="group" aria-label={label} aria-busy={refreshing} className="tptr">
      <View className="tptr-bar">
        <View
          role="button"
          tabIndex={0}
          aria-label={refreshLabel}
          aria-disabled={refreshing}
          className={`tptr-button ${refreshing ? "tptr-disabled" : ""}`}
          onClick={() => !refreshing && onRefresh()}
        >
          <Text aria-hidden={true}>{refreshLabel}</Text>
        </View>
      </View>
      <Scroll
        axis="y"
        className="tptr-scroll"
        onScroll={(e: ScrollEvent) => {
          const top: double = e.offsetY > 0.0 ? e.offsetY : 0.0;
          if ((top > 0.0) !== (offset > 0.0)) {
            setOffset(top);
          }
        }}
        onDrag={drag}
        onSwipe={drag}
      >
        <View
          role="status"
          aria-live="polite"
          className={`tptr-indicator ${armed ? "tptr-dragging" : ""}`}
          style={{ height: `${height}px` }}
        >
          {refreshing && <Spinner label={refreshingLabel} size="sm" />}
          {!refreshing && pull > 0.0 && (
            <Text className="tptr-text">{pull >= threshold ? releaseLabel : pullLabel}</Text>
          )}
        </View>
        <View part="items" className="tptr-items">{children}</View>
      </Scroll>
    </View>
  );
}
