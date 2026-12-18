// SPDX-License-Identifier: MIT

// Corpus fixture: map iteration (issue #1533 follow-up): Object.values(m), a direct map loop
// (which walks the map's keys) and a direct render .map over a map state.

import { useState } from "react";

export function MapLoops({ flags }: { flags: Record<string, boolean> }) {
  const [names, setNames] = useState<Map<string, string>>({ "a": "one", "b": "two" });
  const [last, setLast] = useState<string>("");
  const run = () => {
    for (const key of flags) {
      if (flags[key]) {
        setLast(key);
      }
    }
    for (const value of Object.values(names)) {
      setLast(value);
    }
  };
  return (
    <View onClick={run}>
      {names.map((key) => (
        <Text key={key}>{names[key]}</Text>
      ))}
    </View>
  );
}
