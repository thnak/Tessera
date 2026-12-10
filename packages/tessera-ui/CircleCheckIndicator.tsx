// SPDX-License-Identifier: MIT

// `CircleCheckIndicator`, the round check mark of the Instrument library (docs/specs/components/
// CircleCheckIndicator.md, ADR-064 tier 2; the Astryx `lab` role). It is the filled circle a list row
// or a step shows when its item is done: off draws the empty ring, on fills it with the accent and
// draws the shared `Indicator` check inside. `size` is `md` (default, 20 px) or `sm` (16 px).
//
// Presentational and never focusable: the control or row around it owns the role, the name and the
// state announcement, so the mark is `aria-hidden` exactly like `Indicator`. A caller that needs the
// state spoken passes `label` (for example "Done"), which makes it an `img` with that name instead.
// Parts: `tcci`, `tcci-<size>`, `tcci-on`/`tcci-off` and `tcci-root` from `circle-check.css`, theme tokens
// only.

import { Indicator } from "./Indicator";

export type CircleCheckIndicatorProps = {
  checked?: boolean;
  size?: string;
  label?: string;
};

export function CircleCheckIndicator({
  checked = false,
  size = "md",
  label = "",
}: CircleCheckIndicatorProps) {
  return (
    <View className="tcci-root">
      {label !== "" && (
        <View
          role="img"
          aria-label={label}
          className={`tcci tcci-${size} ${checked ? "tcci-on" : "tcci-off"}`}
        >
          <Indicator shape="check" on={checked} />
        </View>
      )}
      {label === "" && (
        <View
          role="presentation"
          aria-hidden={true}
          className={`tcci tcci-${size} ${checked ? "tcci-on" : "tcci-off"}`}
        >
          <Indicator shape="check" on={checked} />
        </View>
      )}
    </View>
  );
}
