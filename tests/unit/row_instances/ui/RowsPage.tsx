// SPDX-License-Identifier: MIT

// The ADR-165 slice 0 proof: a text input with its own state inside a per-item component, in a
// keyed list whose rows are removed, inserted and reordered.

import { useState } from "tessera";
import { BlurForm } from "./BlurForm";
import { FormRow } from "./FormRow";
import { ItemRow } from "./ItemRow";

type Item = { id: string; title: string };

export function RowsPage() {
  const [items, setItems] = useState<Item[]>([
    { id: "a", title: "alpha" },
    { id: "b", title: "beta" },
    { id: "c", title: "gamma" },
  ]);
  const [added, setAdded] = useState<int>(0);
  return (
    <View>
      <button
        automationId="3001"
        onClick={() => {
          setItems([...items, { id: `n${added}`, title: "new" }]);
          setAdded(added + 1);
        }}
      >
        append
      </button>
      <button
        automationId="3002"
        onClick={() => {
          setItems([...items.slice(0, 1), { id: `n${added}`, title: "new" }, ...items.slice(1)]);
          setAdded(added + 1);
        }}
      >
        insert
      </button>
      <button
        automationId="3003"
        onClick={() =>
          setItems([
            ...items.slice(items.length - 1),
            ...items.slice(1, items.length - 1),
            ...items.slice(0, 1),
          ])}
      >
        swap ends
      </button>
      <button
        automationId="3004"
        onClick={() => setItems([...items.slice(1), ...items.slice(0, 1)])}
      >
        rotate
      </button>
      <button automationId="3005" onClick={() => setItems(items.slice(1))}>
        drop first
      </button>
      <button automationId="3006" onClick={() => setItems(items.slice(0, items.length - 1))}>
        drop last
      </button>
      <BlurForm />
      <View automationId="3010">
        {items.map((item) => (
          <ItemRow
            key={item.id}
            title={item.title}
            onRemove={() => setItems(items.filter((other) => other.id !== item.id))}
          />
        ))}
      </View>
      <View automationId="3020">
        {items.map((item) => (
          <FormRow key={item.id} title={item.title} />
        ))}
      </View>
    </View>
  );
}
