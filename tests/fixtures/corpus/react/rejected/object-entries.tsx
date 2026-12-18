// SPDX-License-Identifier: MIT

// Corpus fixture: Object.entries stays rejected (issue #1533 follow-up) with a named diagnostic
// pointing at Object.keys and m[k], because a map has no key/value pair type.

import { useState } from "react";

export function Entries({ flags }: { flags: Record<string, boolean> }) {
  const [last, setLast] = useState<string>("");
  const run = () => {
    setLast(Object.keys(flags).length > 0 ? "has" : "none");
    setLast(Object.entries(flags).length > 0 ? "entries" : "none");
  };
  return (
    <View onClick={run}>
      <Text>{last}</Text>
    </View>
  );
}
