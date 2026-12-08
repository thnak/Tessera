// SPDX-License-Identifier: MIT

// `Timeline`, the vertical event list of the Instrument library (V1 widget set, data display): a
// named `list` of `TimelineItem`s (TimelineItem.tsx) in the Children slot, parts and look in
// `timeline.css`. It owns no state and is not interactive.
//
// Accessibility: `role="list"` named by `label`; each item is a `listitem` read in document order
// (time, title, body). The marker and the line are decorative.

import { Children } from "tessera";

export type TimelineProps = { label: string; children: Children };

export function Timeline({ label, children }: TimelineProps) {
  return (
    <View role="list" aria-label={label} className="ttl">
      {children}
    </View>
  );
}
