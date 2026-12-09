// SPDX-License-Identifier: MIT

// Corpus fixture: `Set<string>` selection state (ADR-111 item 4): a unique list, `new Set()` is the
// empty list.

import { useState } from "react";

export function Picker() {
  const [picked, setPicked] = useState<Set<string>>(new Set());
  return (
    <div className="picker">
      <span className="picker-label">picked</span>
    </div>
  );
}
