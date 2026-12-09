// SPDX-License-Identifier: MIT

// Corpus fixture: an immutable list update with an array spread (ADR-111 item 3): the spread is one
// `listConcat` assigned whole to the list state.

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
