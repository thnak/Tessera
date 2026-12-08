// SPDX-License-Identifier: MIT

// Corpus fixture: `Set<string>` selection state (ADR-111 item 4). A keyed collection type does not
// exist yet; the help text points at a list.

import { useState } from "react";

export function Picker() {
  const [picked, setPicked] = useState<Set<string>>(new Set());
  return (
    <div className="picker">
      <span className="picker-label">picked</span>
    </div>
  );
}
