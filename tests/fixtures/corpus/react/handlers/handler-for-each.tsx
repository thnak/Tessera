// SPDX-License-Identifier: MIT

// Corpus fixture: `forEach` in handlers over a list, a filtered list and a map (issue #1533).

import { useState } from "react";

export function Tally() {
  const [items, setItems] = useState<string[]>(["a", "b"]);
  const [weights, setWeights] = useState<Map<string, int>>(new Map());
  const [total, setTotal] = useState<int>(0);
  const count = () => {
    items.forEach((item) => {
      if (item === "") return;
      setTotal(total + 1);
    });
    weights.forEach((weight) => setTotal(total + weight));
  };
  return (
    <View onClick={count}>
      <Text>{total}</Text>
      <View onClick={() => setItems([])} />
      <View onClick={() => setWeights(new Map())} />
      <View onClick={() => items.filter((x) => x !== "a").forEach((x) => setTotal(x.length))} />
    </View>
  );
}
