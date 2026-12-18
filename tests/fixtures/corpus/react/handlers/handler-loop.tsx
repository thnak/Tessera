// SPDX-License-Identifier: MIT

// Corpus fixture: a `let` accumulator and a `for...of` loop inside a handler. Issue #1533
// follow-up: the accumulating form folds to a `reduce` local (ADR-111); the fixture measures the
// accepted shape.

import { useState } from "react";

export function SumButton({ values }: { values: int[] }) {
  const [total, setTotal] = useState<int>(0);
  const sum = () => {
    let running = 0;
    for (const value of values) {
      running += value;
    }
    setTotal(running);
  };
  return (
    <div className="sum" onClick={sum}>
      <span className="sum-value">{total}</span>
    </div>
  );
}
