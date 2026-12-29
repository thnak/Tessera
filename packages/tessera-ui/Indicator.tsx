// SPDX-License-Identifier: MIT

// `Indicator`, the tier-3 selection mark of the Instrument library (ADR-064 item 3). It is the
// small drawn mark a control puts inside its box: a check for a checked checkbox, a dot for a
// selected radio, a dash for the mixed state. `Checkbox`, `Radio` and any caller that draws its own
// box share it instead of each repeating the mark's shape, colour and hover treatment.
//
// It is presentational and never focusable: the control around it owns the role, the name, the
// keyboard and the hit target; an Indicator only reports which mark to draw through `shape` and
// `on`. Parts: `tind` and `tind-<shape>` from `indicator.css`, theme tokens only. The mark is
// `aria-hidden` because the control announces its own state through `aria-checked`.

export type IndicatorProps = {
  // check, dot, dash or none.
  shape?: string;
  // Draws the mark in its "on" colour; off leaves the box empty.
  on?: boolean;
};

export function Indicator({ shape = "check", on = false }: IndicatorProps) {
  return (
    <View
      role="presentation"
      aria-hidden={true}
      className={`tind tind-${shape} ${on ? "tind-on" : "tind-off"}`}
    >
      {on && shape === "check" && <View className="tind-mark-check"></View>}
      {on && shape === "dot" && <View className="tind-mark-dot"></View>}
      {on && shape === "dash" && <View className="tind-mark-dash"></View>}
    </View>
  );
}
