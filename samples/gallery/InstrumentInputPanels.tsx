// SPDX-License-Identifier: MIT

// Panels 02 (text input) and 03 (selection) of the Instrument Controls page (#1885), ported from
// tools/reference/instrument-mock/src/screens/Controls.tsx. The controls are the library components
// (TextField, Select, Checkbox, Switch, RadioGroup/Radio, Range); samples/gallery/instrument.css
// paints their parts with the material recipes under `.ip-page`, so the library sheet stays the
// flat Instrument look for every other page. The rendered DOM is mirrored element for element by
// tools/parity/instrument.html.
//
// Gaps recorded on #1885: TextField has no `forceFocus` or `mono` prop and Select renders no visible
// label or inline listbox, so the page wraps them in `.ip-focus` / `.ip-mono` / `.ip-field` to fake
// the reference states with its own stylesheet instead of adding a library API. The error note has
// no leading LED slot for the mock's `.m-led-warn`.

import { useState } from "tessera";
import { TextField } from "./TextField";
import { Select } from "./Select";
import { Checkbox } from "./Checkbox";
import { Switch } from "./Switch";
import { RadioGroup } from "./RadioGroup";
import { Radio } from "./Radio";
import { Range } from "./Range";

export function InstrumentInputPanels() {
  const [level, setLevel] = useState<int>(40);
  return (
    <View className="columns">
      <View className="tpanel m-plate">
        <View className="tpanel-header">
          <Text className="tpanel-index m-index">02</Text>
          <Text className="tpanel-title m-display">Text input</Text>
          <View className="tpanel-rule m-engrave"></View>
        </View>
        <View className="tpanel-body">
          <TextField label="Default" defaultValue="" placeholder="Placeholder" />
          <View className="ip-focus">
            <TextField label="Focused" defaultValue="Bench 3" />
          </View>
          <View className="ip-mono">
            <TextField label="Invalid" defaultValue="10.0.4" error="Use host:port." />
          </View>
          <TextField label="Disabled" defaultValue="read only" disabled={true} />
          <View className="ip-field">
            <Text className="ttf-label">Select</Text>
            <Select label="Select" options={["48 kHz"]} defaultValue={1} />
          </View>
        </View>
      </View>

      <View className="tpanel m-plate">
        <View className="tpanel-header">
          <Text className="tpanel-index m-index">03</Text>
          <Text className="tpanel-title m-display">Selection</Text>
          <View className="tpanel-rule m-engrave"></View>
        </View>
        <View className="tpanel-body">
          <Checkbox label="Checked" controlled={true} checked={true} onToggle={() => {}}>
            <Text>Checked</Text>
          </Checkbox>
          <Checkbox label="Unchecked" controlled={true} checked={false} onToggle={() => {}}>
            <Text>Unchecked</Text>
          </Checkbox>
          <Checkbox
            label="Disabled checked"
            controlled={true}
            checked={true}
            disabled={true}
            onToggle={() => {}}
          >
            <Text>Disabled checked</Text>
          </Checkbox>
          <Switch label="Switch" controlled={true} checked={true} onToggle={() => {}}>
            <Text>Switch</Text>
          </Switch>
          <Switch
            label="Switch disabled"
            controlled={true}
            checked={true}
            disabled={true}
            onToggle={() => {}}
          >
            <Text>Switch disabled</Text>
          </Switch>
          <View className="ip-field">
            <Text className="ttf-label">Radio group</Text>
            <RadioGroup label="Radio group">
              <Radio label="One" selected={true} onSelect={() => {}}>
                <Text>One</Text>
              </Radio>
              <Radio label="Two" selected={false} onSelect={() => {}}>
                <Text>Two</Text>
              </Radio>
              <Radio label="Off" selected={false} disabled={true} onSelect={() => {}}>
                <Text>Off</Text>
              </Radio>
            </RadioGroup>
          </View>
          <View className="ip-slider">
            <View className="ip-slider-head">
              <Text className="ttf-label">Slider</Text>
              <Text className="ip-slider-value m-well m-glow mono">{`${level}%`}</Text>
            </View>
            <Range label="Slider" value={level} controlled={true} onChange={(v: int) => setLevel(v)} />
          </View>
          <View className="ip-slider">
            <View className="ip-slider-head">
              <Text className="ttf-label">Slider disabled</Text>
              <Text className="ip-slider-value m-well m-glow mono">70%</Text>
            </View>
            <Range label="Slider disabled" value={70} controlled={true} disabled={true} />
          </View>
        </View>
      </View>
    </View>
  );
}
