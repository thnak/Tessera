// SPDX-License-Identifier: MIT

// Corpus fixture: a block `useMemo` that accumulates with a loop (issue #1533).

import { useMemo, useState } from "react";

export function Totals() {
  const [prices, setPrices] = useState<int[]>([3, 4]);
  const total = useMemo(() => {
    let sum = 0;
    for (const price of prices) {
      sum += price;
    }
    return sum;
  }, [prices]);
  return <Text onClick={() => setPrices([])}>{total}</Text>;
}
