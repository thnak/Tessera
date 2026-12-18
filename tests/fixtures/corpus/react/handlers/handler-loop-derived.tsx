// SPDX-License-Identifier: MIT

// Corpus fixture: handler loops over derived sources (issue #1533): an array spread, a Set and
// the keys of a Record map. Each is a list source without a native fallback.

import { useState } from "react";

export function DerivedLoops({ rows }: { rows: string[] }) {
  const [picked, setPicked] = useState<Set<string>>(new Set());
  const [flags, setFlags] = useState<Record<string, boolean>>({ "a": true });
  const [total, setTotal] = useState<int>(0);
  const go = () => {
    for (const row of [...rows, "last"]) {
      if (row !== "last") {
        setTotal(total + 1);
      }
    }
    for (const row of new Set(rows)) {
      setPicked(new Set([...picked, row]));
    }
    for (const key of Object.keys(flags)) {
      if (flags[key]) {
        setTotal(total + 2);
      }
    }
  };
  return <View onClick={go}><Text>{total}</Text></View>;
}
