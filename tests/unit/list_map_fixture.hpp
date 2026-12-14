// SPDX-License-Identifier: MIT

// The TSX of the value `.map`/`.reduce` fixture (issue #1533), shared by
// `codegen_list_map_tests` (the committed goldens under tests/golden/codegen/list_map that
// `codegen_list_map_runtime_tests` compiles against the developer classes in
// tests/unit/codegen_base/fixtures/list_map).
//
// - `Board` seeds a row list in state, a button handler computes the derived ids with a value
//   `.map` (with and without the index), the total with `.reduce`, renders the mapped ids, and
//   shows a chained filter -> map -> reduce total in text.
// - `Echo` renders the same chains in text position, so the fold's text typing is pinned too.

#pragma once

namespace list_map_fixture {

inline constexpr const char* kBoard = R"(import { useState } from "tessera";
export type Row = { id: int; label: string };
export function Board() {
  const [rows, setRows] = useState<Row[]>([
    { id: 3, label: "c" },
    { id: 1, label: "a" },
    { id: 2, label: "b" },
  ]);
  const [ids, setIds] = useState<int[]>([]);
  const [total, setTotal] = useState<int>(0);
  const sum = () => {
    setIds(rows.map((r) => r.id));
    setTotal(rows.reduce((acc, r) => acc + r.id, 0));
  };
  return (
    <View className="board">
      <Text>{rows.map((r, i) => i + r.id).reduce((acc, v) => acc + v, 0)}</Text>
      <Button onClick={sum}>Sum</Button>
      <Text>{ids.map((id) => id).reduce((acc, v) => acc + v, 0)}</Text>
      <Text>{total}</Text>
    </View>
  );
}
)";

inline constexpr const char* kEcho = R"(import { useState } from "tessera";
export function Echo({ rows }: { rows: int[] }) {
  const [total, setTotal] = useState<int>(0);
  const sum = () => {
    setTotal(rows.filter((r) => r > 1).map((r) => r * 2).reduce((acc, r) => acc + r, 0));
  };
  return (
    <View className="echo">
      <Button onClick={sum}>Sum</Button>
      <Text>{total}</Text>
    </View>
  );
}
)";

} // namespace list_map_fixture
