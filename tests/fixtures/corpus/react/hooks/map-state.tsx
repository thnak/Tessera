// SPDX-License-Identifier: MIT

// Corpus fixture: `Record<string, boolean>` state (ADR-111 item 4): the keyed collection `map<string,bool>`,
// `{}` is the empty map.

import { useState } from "react";

export function Flags() {
  const [flags, setFlags] = useState<Record<string, boolean>>({});
  return (
    <div className="flags">
      <span className="flags-label">flags</span>
    </div>
  );
}
