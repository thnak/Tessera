// SPDX-License-Identifier: MIT

// Corpus fixture: a bare `number` in a prop and in state (ADR-111 item 5). The rejection stays; its
// help text names the likely `int` or `float` from the name.

import { useState } from "react";

export function Stepper({ pageSize }: { pageSize: number }) {
  const [price, setPrice] = useState<number>(0);
  return (
    <div className="stepper" onClick={() => setPrice(price + 1)}>
      <span className="stepper-size">{pageSize}</span>
    </div>
  );
}
