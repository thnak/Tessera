// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

// The evaluator gaps of ADR-122 / issue #1566 as minimal TSX: each case is run through the sandbox
// by `genui_spike_bench gaps` (a report) and by genui_spike_gaps_tests (which pins today's outcome,
// so a fix shows up as a test to update, not as silence).
namespace tessera::genui_spike {

struct Gap {
    std::string_view id;
    std::string_view title;
    std::string_view source;
    // The label of the node to click after the build, or empty for none.
    std::string_view click;
    // The outcome today: `ok`, `compile:<code>`, `build:<code>` or `click:unrun`.
    std::string_view expected;
};

inline constexpr Gap kGaps[] = {
    {"payload_scalar_prop", "scalar callback payload (Checkbox onChange: (v: bool))",
     R"tsx(import { useState } from "tessera";
import { Checkbox } from "tessera-ui/Checkbox";
export function A() {
  const [a, setA] = useState<bool>(false);
  return (
    <View>
      <Checkbox label="Agree" checked={a} controlled={true} onChange={(v: bool) => setA(v)}>
        <Text>Agree</Text>
      </Checkbox>
      <Text>{a ? "on" : "off"}</Text>
    </View>
  );
})tsx",
     "Agree", "ok:ran"},
    {"payload_record_input", "record payload from an input (TextInput onChange: TextChangeEvent)",
     R"tsx(import { useState, TextChangeEvent } from "tessera";
export function A() {
  const [text, setText] = useState<string>("");
  return (
    <View>
      <TextInput value={text} onChange={(e: TextChangeEvent) => setText(e.value)} aria-label="Name" />
      <Text>{text}</Text>
    </View>
  );
})tsx",
     "", "ok"},
    {"dynamic_inline_style", "dynamic inline style value (style={{ width: w }})",
     R"tsx(import { useState } from "tessera";
export function A() {
  const [w, setW] = useState<int>(40);
  return (
    <View onClick={() => setW(w + 20)} aria-label="Grow" style={{ width: w, height: 20 }}>
      <Text>{w}</Text>
    </View>
  );
})tsx",
     "Grow", "ok:ran"},
    {"custom_element", "CustomElement (a native-render element tag)",
     R"tsx(export function A() {
  return <View><native-chart kind="bar" /></View>;
})tsx",
     "", "compile:TESSERA_JSX_SUBSET_HTML_TAG"},
    {"virtual_list", "virtual collection (VirtualList over a live collection)",
     R"tsx(import { useState } from "tessera";
export function A() {
  const [rows, setRows] = useState<string[]>(["a", "b", "c"]);
  return <VirtualList itemSize={24}>{rows.map((r) => <Text key={r}>{r}</Text>)}</VirtualList>;
})tsx",
     "", "build:TESSERA_SCENE_UNSUPPORTED"},
    {"nested_list_templates", "nested list templates (a map inside a map)",
     R"tsx(import { useState } from "tessera";
export function A() {
  const [groups, setGroups] = useState<string[]>(["Fruit", "Veg"]);
  const [items, setItems] = useState<string[]>(["apple", "leek"]);
  return (
    <View>
      {groups.map((g) => (
        <View key={g}>
          <Text>{g}</Text>
          {items.map((i) => <Text key={i}>{i}</Text>)}
        </View>
      ))}
    </View>
  );
})tsx",
     "", "build:TESSERA_SCENE_UNSUPPORTED"},
    {"list_of_records_state", "a list of records in state, mapped",
     R"tsx(import { useState } from "tessera";
type Row = { id: int; name: string };
export function A() {
  const [rows, setRows] = useState<Row[]>([{ id: 1, name: "a" }, { id: 2, name: "b" }]);
  return <View>{rows.map((r) => <Text key={r.id}>{r.name}</Text>)}</View>;
})tsx",
     "", "compile:TESSERA_IR_UNSUPPORTED"},
    {"loop_item_in_handler", "a loop item read inside an event handler",
     R"tsx(import { useState } from "tessera";
export function A() {
  const [sel, setSel] = useState<string>("");
  const [names, setNames] = useState<string[]>(["a", "b"]);
  return (
    <View>
      {names.map((n) => <View key={n} aria-label={n} onClick={() => setSel(n)}><Text>{n}</Text></View>)}
      <Text>{sel}</Text>
    </View>
  );
})tsx",
     "b", "ok:ran"},
    {"index_expression", "array indexing (names[0])",
     R"tsx(import { useState } from "tessera";
export function A() {
  const [names, setNames] = useState<string[]>(["a", "b"]);
  return <Text>{names[0]}</Text>;
})tsx",
     "", "compile:TESSERA_JSX_SUBSET_MEMBER"},
    {"array_methods", "array and number helpers (length, filter, join, toFixed, Math.max)",
     R"tsx(import { useState } from "tessera";
export function A() {
  const [xs, setXs] = useState<int[]>([1, 2, 3]);
  return <Text>{`${xs.length} ${xs.filter((x) => x > 1).length}`}</Text>;
})tsx",
     "", "ok"},
    {"to_fixed", "number formatting (toFixed)",
     R"tsx(export function A() {
  const total = 2.5;
  return <Text>{total.toFixed(1)}</Text>;
})tsx",
     "", "ok"},
    {"math_max", "Math helpers (Math.max)",
     R"tsx(export function A() {
  return <Text>{Math.max(1, 2)}</Text>;
})tsx",
     "", "compile:TESSERA_IR_UNSUPPORTED"},
    {"text_join", "string join and map to string",
     R"tsx(import { useState } from "tessera";
export function A() {
  const [xs, setXs] = useState<string[]>(["a", "b"]);
  return <Text>{xs.join(", ")}</Text>;
})tsx",
     "", "compile:TESSERA_JSX_SUBSET_ARRAY_METHOD"},
    {"inline_svg_path", "inline SVG path (a model drawing a sparkline)",
     R"tsx(export function A() {
  return <svg viewBox="0 0 10 10"><path d="M0 0L10 10" /></svg>;
})tsx",
     "", "ok"},
    {"image_url", "external image URL (policy: no external URLs)",
     R"tsx(export function A() {
  return <Image src="https://example.com/a.png" aria-label="x" />;
})tsx",
     "", "compile:GENUI_URL_DENIED"},
};

} // namespace tessera::genui_spike
