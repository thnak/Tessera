// SPDX-License-Identifier: MIT

// `Spinner`, the indeterminate activity indicator of the Instrument library (issue #240, stage 1
// feedback). One `progressbar` View without `aria-valuenow`, which is how the platform tree says
// "busy, no known progress"; `label` names what is loading. The turning ring is the `tspn-spin`
// animation in `progress.css`, so it is a style, not state, and it stops under
// `prefers-reduced-motion`. Parts: `tspn` (the ring), `tspn-dot` (the mark that makes the turn visible).

export type SpinnerProps = { label: string };

export function Spinner({ label }: SpinnerProps) {
  return (
    <View role="progressbar" aria-label={label} className="tspn">
      <View className="tspn-dot"></View>
    </View>
  );
}
