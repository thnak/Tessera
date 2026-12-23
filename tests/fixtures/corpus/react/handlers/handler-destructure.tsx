// SPDX-License-Identifier: MIT

// Corpus fixture: destructured fields of a row in a handler loop (issue #1533).

import { useState } from "react";

type Line = { sku: string; qty: int };

export function Cart() {
  const [lines, setLines] = useState<Line[]>([{ sku: "a", qty: 2 }]);
  const [units, setUnits] = useState<int>(0);
  const [last, setLast] = useState<string>("");
  const sum = () => {
    for (const { sku, qty } of lines) {
      setUnits(units + qty);
      setLast(sku);
    }
    lines.forEach((line) => {
      const { qty: count } = line;
      setUnits(units + count);
    });
  };
  return (
    <View onClick={sum}>
      <Text>{units}</Text>
      <Text>{last}</Text>
      <View onClick={() => setLines([])} />
    </View>
  );
}
