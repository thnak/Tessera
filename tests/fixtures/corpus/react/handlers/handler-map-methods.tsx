// SPDX-License-Identifier: MIT

// Corpus fixture: the iteration methods of a map and of a set (issue #1533).

import { useState } from "react";

export function Palette() {
  const [colors, setColors] = useState<Map<string, string>>(new Map());
  const [picked, setPicked] = useState<Set<string>>(new Set());
  const [summary, setSummary] = useState<string>("");
  const run = () => {
    for (const [name, value] of colors) {
      setSummary(`${name}=${value}`);
    }
    for (const [name] of colors.entries()) {
      setSummary(name);
    }
    setSummary(`${[...colors.values()].length + Array.from(picked).length}`);
  };
  return (
    <View onClick={run}>
      <Text>{summary}</Text>
      <View onClick={() => setColors(new Map())} />
      <View onClick={() => setPicked(new Set())} />
      {Array.from(colors.keys()).map((name) => (
        <Text key={name}>{name}</Text>
      ))}
      {Object.entries(colors)
        .filter(([name]) => name !== "")
        .map(([name, value]) => (
          <Text key={name}>{value}</Text>
        ))}
    </View>
  );
}
