// SPDX-License-Identifier: MIT

// Corpus fixture: destructured map entries and `.size` (issue #1533): `for (const [k, v] of
// Object.entries(m))`, `Object.entries(m).map(([k, v]) => ...)` in render and `map.size`.

import { useState } from "react";

export function MapEntries() {
  const [counts, setCounts] = useState<Record<string, int>>({ "a": 1, "b": 2 });
  const [total, setTotal] = useState<int>(0);
  const run = () => {
    for (const [name, value] of Object.entries(counts)) {
      if (name !== "") {
        setTotal(value + counts.size);
      }
    }
  };
  return (
    <View onClick={run}>
      <Text>{total}</Text>
      {Object.entries(counts).map(([name, count]) => (
        <Text key={name} onClick={() => setCounts({ ...counts, [name]: count + 1 })}>
          {`${name}: ${count}`}
        </Text>
      ))}
    </View>
  );
}
