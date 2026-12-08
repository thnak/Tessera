// SPDX-License-Identifier: MIT

// `Gauge`, a scalar reading in a known range of the Instrument library (ADR-064 Data display). It is
// the Meter pattern with a large readout: the `Progress` behavior primitive for the semantics, a
// flex-grow fill, and the zone colour of `Meter` (the region of `value` against `low` and `high` is
// compared with the region of `optimum`: same is good, neighbouring warn, far bad). All numbers are
// integers; `low`, `high` and `optimum` default to 0, 100 and 50.
// Form: a SEMICIRCULAR OR RING ARC IS NOT DRAWN. The subset has no int division (`/` is float) to
// quantise the angle into classes, no dynamic `conic-gradient` argument and no path/arc node, so the
// closest honest form is a bar gauge: readout above, bar, `min` and `max` scale labels below.
// `valueText` is the caller-formatted readout ("72 %"); empty shows the integer value.
// Parts: `tgau`, `tgau-readout`, `tgau-box`, `tgau-zone`, `tgau-track`, `tgau-fill`, `tgau-rest`,
// `tgau-scale`, `tgau-good|warn|bad`, from `gauge.css`.
//
// Accessibility: `progressbar` (the engine has no `meter` role; Meter does the same) named
// "<label>: <readout>", with `aria-valuenow/min/max`; the zone colour is not spoken, so state it in
// `valueText` ("72 % (high)") when it matters (WCAG 1.4.1). Not focusable.

import { Progress } from "./primitives/Progress";

export type GaugeProps = {
  label: string;
  value?: int;
  min?: int;
  max?: int;
  low?: int;
  high?: int;
  optimum?: int;
  valueText?: string;
};

export function Gauge({
  label,
  value = 0,
  min = 0,
  max = 100,
  low = 0,
  high = 100,
  optimum = 50,
  valueText = "",
}: GaugeProps) {
  const gap = (value < low ? 0 : value > high ? 2 : 1) - (
    optimum < low ? 0 : optimum > high ? 2 : 1
  );
  return (
    <View className="tgau">
      <Text className="tgau-readout">{valueText !== "" ? valueText : `${value}`}</Text>
      <Progress
        label={`${label}: ${valueText !== "" ? valueText : `${value}`}`}
        value={value}
        min={min}
        max={max}
        className="tgau-box"
      >
        <View className={gap === 0 ? "tgau-zone tgau-good" : gap === 1 ||
          gap === -1 ? "tgau-zone tgau-warn" : "tgau-zone tgau-bad"}>
          <View className="tgau-track">
            <View
              className="tgau-fill"
              style={{ flexGrow: clamp(value - min, 0, max - min) }}
            ></View>
            <View
              className="tgau-rest"
              style={{ flexGrow: clamp(max - value, 0, max - min) }}
            ></View>
          </View>
        </View>
      </Progress>
      <View className="tgau-scale" aria-hidden={true}>
        <Text>{`${min}`}</Text>
        <Text>{`${max}`}</Text>
      </View>
    </View>
  );
}
