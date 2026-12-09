// SPDX-License-Identifier: MIT

// Corpus fixture: `Record<string, boolean>` state (ADR-111 item 4). A dynamic-key collection needs a map
// type, which does not exist yet; the help text points at a list of records.

import { useState } from "react";

export function Flags() {
  const [flags, setFlags] = useState<Record<string, boolean>>({});
  return (
    <div className="flags">
      <span className="flags-label">flags</span>
    </div>
  );
}
