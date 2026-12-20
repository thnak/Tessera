// SPDX-License-Identifier: MIT

// Panel 04 (instrument parts) of the Instrument Controls page (#1885), ported from
// tools/reference/instrument-mock/src/screens/Controls.tsx. SegmentedControl and Meter are library
// components (ADR-064 item 3 and ADR-059 group E); the LCD well and the inverse band are the
// material recipes (`m-well`, `m-chamfer`, `m-inverse`, `m-glow`) from samples/gallery/material.css,
// and samples/gallery/instrument.css paints the library parts. tools/parity/instrument.html mirrors
// the rendered DOM.
//
// Gaps recorded on #1885: there is no Knob component in the library, so the reference's large Dial
// and the small Macro knob of the inverse band are omitted rather than approximated. Porting the
// mock's Knob would need `repeating-conic-gradient` tick rings, an element `mask` intersected with a
// conic travel mask (`mask-composite`), and a `filter: drop-shadow(0 0 6px var(--mat-signal-glow))`
// glow; `var()` inside `drop-shadow` is #1883 (open). The library Meter is a single horizontal bar;
// the mock's two-column L/R LED meter is not expressible without a new component.

import { useState } from "tessera";
import { SegmentedControl } from "./SegmentedControl";
import { Meter } from "./Meter";

export function InstrumentPartsPanel() {
  const [mode, setMode] = useState<int>(2);
  return (
    <View className="tpanel m-plate">
      <View className="tpanel-header">
        <Text className="tpanel-index m-index">04</Text>
        <Text className="tpanel-title m-display">Instrument parts</Text>
        <View className="tpanel-rule m-engrave"></View>
        <Text className="tpanel-meta m-micro">knob · segmented · meter · well</Text>
      </View>
      <View className="tpanel-body">
        <View className="parts-row">
          <View className="parts-stack">
            <Text className="m-micro">Segmented</Text>
            <SegmentedControl
              label="Mode"
              options={["Log", "Lin", "dB"]}
              value={mode}
              onChange={(i: int) => setMode(i)}
            />
            <View className="parts-lcd m-well m-chamfer">
              <Text className="mono m-glow">48.20 MB/s</Text>
              <Text className="m-micro">LCD well</Text>
            </View>
          </View>
          <View className="parts-meter">
            <Meter label="Level" value={90} low={55} high={80} optimum={60} />
            <View className="parts-meter-labels m-micro">
              <Text>L</Text>
              <Text>R</Text>
            </View>
          </View>
          <View className="parts-band m-inverse">
            <SegmentedControl
              label="Inverse mode"
              options={["Log", "Lin"]}
              value={mode}
              onChange={(i: int) => setMode(i)}
            />
          </View>
        </View>
      </View>
    </View>
  );
}
