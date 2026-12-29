// SPDX-License-Identifier: MIT

// The pickers gallery page: ColorPicker uncontrolled with alpha and swatches, controlled by the page,
// and disabled. The page prints what each picker reported, so the runtime test reads it.

import { useState } from "tessera";
import { ColorPicker } from "./ColorPicker";

export function PickersPage() {
  const [accent, setAccent] = useState<string>("#e8590c");
  const [reported, setReported] = useState<string>("none");
  return (
    <View className="g-page">
      <Text className="g-title">ColorPicker</Text>
      <ColorPicker
        label="Fill"
        defaultValue="#3366cc80"
        alpha={true}
        swatches={["#e03131", "#2f9e44", "#1971c2", "#000000"]}
        onChange={(v: string) => setReported(v)}
      />
      <ColorPicker label="Accent" value={accent} onChange={(v: string) => setAccent(v)} />
      <Text className="g-note">
        {accent} {reported}
      </Text>
      <ColorPicker label="Locked" defaultValue="#868e96" disabled={true} />
    </View>
  );
}
