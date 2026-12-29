// SPDX-License-Identifier: MIT

// The value-shaped form tags (issues #1132 and #1133): `<select>` with `<option>` children and
// `input type="date"|"time"|"file"`, written as in React. Each lowers onto an adapter of the library
// (`HtmlSelect`, `HtmlDateInput`, `HtmlTimeInput`, `HtmlFileInput`) that speaks HTML's strings, so
// the state here is strings (docs/specs/jsx-intrinsics-v1/html-aliases.md section 3.8).

import { useState } from "tessera";
import { HtmlSelect } from "./HtmlSelect";
import { HtmlDateInput } from "./HtmlDateInput";
import { HtmlTimeInput } from "./HtmlTimeInput";
import { HtmlFileInput } from "./HtmlFileInput";

type Drink = { id: string; name: string; sold: boolean };

export function FormTagsPage() {
  const [fruit, setFruit] = useState<string>("banana");
  const [drink, setDrink] = useState<string>("");
  const [day, setDay] = useState<string>("2026-12-18");
  const [at, setAt] = useState<string>("09:30");
  const [file, setFile] = useState<string>("");
  const [browsed, setBrowsed] = useState<int>(0);
  const [size, setSize] = useState<string>("");
  const pick = (e) => setSize(e.target.value);
  const [drinks, setDrinks] = useState<Drink[]>([
    { id: "tea", name: "Tea", sold: false },
    { id: "coffee", name: "Coffee", sold: true },
    { id: "water", name: "Water", sold: false },
  ]);
  return (
    <View className="g-page">
      <Text className="g-title">select, date, time, file</Text>
      <select aria-label="Fruit" value={fruit} onChange={(e) => setFruit(e.target.value)}>
        <option value="apple">Apple</option>
        <option value="banana">Banana</option>
        <option value="cherry">Cherry</option>
      </select>
      <select aria-label="Drink" onChange={setDrink}>
        <option value="">None</option>
        {drinks.map((d) => <option key={d.id} value={d.id} disabled={d.sold}>{d.name}</option>)}
      </select>
      <select aria-label="Size" defaultValue="m" onChange={pick}>
        <option value="s">Small</option>
        <option value="m">Medium {browsed}</option>
        {browsed > 0 && <option value="l">Large</option>}
      </select>
      <input type="date" aria-label="Day" value={day} onChange={(e) => setDay(e.target.value)} />
      <input type="time" aria-label="At" value={at} onChange={(e) => setAt(e.target.value)} />
      <input
        type="file"
        aria-label="Photo"
        value={file}
        onClick={() => {
          setBrowsed(browsed + 1);
          setFile("cat.png");
        }}
        onChange={(e) => setFile(e.target.value)}
      />
      <Text className="g-note">{fruit}/{drink}/{size}/{day}/{at}/{file}</Text>
    </View>
  );
}
