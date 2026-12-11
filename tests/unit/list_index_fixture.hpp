// SPDX-License-Identifier: MIT

// The TSX of the list indexing fixture (issue #1610, ADR-134), shared by lowering_list_index_tests
// and codegen_list_index_tests (the committed goldens under tests/golden/codegen/list_index that
// codegen_list_index_runtime_tests drives).
//
// - `Rows` takes a record list prop and reads `rows[at].label` (zero fallback),
//   `rows[at]?.hint ?? "none"` (a caller fallback) and the rows through a `.map`.
// - `Picker` shows its indexed slot's entry count (`panels.length`) and clamps the index with it.
// - `Board` holds a `useState<Row[]>` of object literals and a `string[]`, reads `names[at]`, and
//   passes the record list as is and filtered.

#pragma once

namespace list_index_fixture {

inline constexpr const char* kRows = R"(export type Row = { label: string; hint: string };
type RowsProps = { rows?: Row[]; at?: int };
export function Rows({ rows = [], at = 0 }: RowsProps) {
  return (
    <View className="rows">
      <Text>{rows[at].label}</Text>
      <Text>{rows[at]?.hint ?? "none"}</Text>
      {rows.map((row, i) => (
        <Text key={i}>{row.label}</Text>
      ))}
    </View>
  );
}
)";

inline constexpr const char* kPicker = R"(import type { ReactNode } from "react";
type PickerProps = { active: int; panels: ReactNode[] };
export function Picker({ active, panels }: PickerProps) {
  return (
    <View className="picker">
      <Text>{`${panels.length}`}</Text>
      {panels[active < 0 || active >= panels.length ? 0 : active]}
    </View>
  );
}
)";

inline constexpr const char* kBoard = R"(import { useState } from "tessera";
import { Picker } from "./Picker";
import { Rows } from "./Rows";
import type { Row } from "./Rows";
export function Board() {
  const [rows, setRows] = useState<Row[]>([
    { label: "a", hint: "x" },
    { label: "b", hint: "" },
  ]);
  const [names, setNames] = useState<string[]>(["n0", "n1"]);
  const [at, setAt] = useState<int>(0);
  return (
    <View className="board">
      <Text>{names[at]}</Text>
      <Text>{names[at + 1] ?? "end"}</Text>
      <Rows rows={rows} at={at} />
      <Rows rows={rows.filter((r) => r.hint !== "")} at={at} />
      <Picker active={at} panels={[<Text>p0</Text>, <Text>p1</Text>]} />
    </View>
  );
}
)";

} // namespace list_index_fixture
