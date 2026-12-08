// SPDX-License-Identifier: MIT

// Corpus fixture: a block-body `useMemo` of `const` locals and one `return` (ADR-111 item 2). The
// front end folds it into the one expression it computes, so the file is accepted like the
// expression-body form.

import { useMemo, useState } from "react";

export function OpenRows({ rows }: { rows: string[] }) {
  const [query, setQuery] = useState<string>("");
  const visible = useMemo(() => {
    const needle = query;
    const matching = rows.filter((row) => row.startsWith(needle));
    return matching;
  }, [rows, query]);
  return (
    <div className="open-rows">
      <input value={query} onChange={(value: string) => setQuery(value)} />
      {visible.map((row) => (
        <span key={row} className="open-row">{row}</span>
      ))}
    </div>
  );
}
