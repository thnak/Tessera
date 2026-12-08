// SPDX-License-Identifier: MIT

// Corpus fixture: a `for...of` over a list prop inside a handler (ADR-111 item 1). A loop in a
// handler is not accepted yet; the fixture records the code and the help text a port sees.

import { useState } from "react";

export function ClearAll({ ids }: { ids: string[] }) {
  const [last, setLast] = useState<string>("");
  const run = () => {
    for (const id of ids) {
      setLast(id);
    }
  };
  return (
    <div className="clear-all" onClick={run}>
      <span className="clear-all-last">{last}</span>
    </div>
  );
}
