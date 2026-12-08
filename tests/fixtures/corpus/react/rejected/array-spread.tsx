// SPDX-License-Identifier: MIT

// Corpus fixture: an immutable list update with an array spread (ADR-111 item 3). A list-valued
// state write has no IR form yet, so the spread is its own code rather than a parse error.

import { useState } from "react";

export function TagList() {
  const [tags, setTags] = useState<string[]>([]);
  const [draft, setDraft] = useState<string>("");
  return (
    <div className="tag-list" onClick={() => { setTags([...tags, draft]); setDraft(""); }}>
      <span className="tag-draft">{draft}</span>
    </div>
  );
}
