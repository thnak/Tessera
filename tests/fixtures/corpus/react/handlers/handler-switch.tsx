// SPDX-License-Identifier: MIT

// Corpus fixture: a handler `switch` with grouped cases and a `default` (issue #1533).

import { useState } from "react";

export function KeyMenu() {
  const [mode, setMode] = useState<string>("list");
  const [open, setOpen] = useState<int>(0);
  const step = () => {
    switch (mode) {
      case "list":
        setMode("grid");
        break;
      case "grid":
      case "table": {
        setMode("list");
        setOpen(open + 1);
        break;
      }
      default:
        setMode("list");
    }
  };
  return (
    <View onClick={step}>
      <Text>{mode}</Text>
      <Text>{open}</Text>
    </View>
  );
}
