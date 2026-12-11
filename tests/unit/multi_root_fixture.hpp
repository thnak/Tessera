// SPDX-License-Identifier: MIT

// The TSX of the multi-root component fixtures (ADR-133, docs/specs/ir-v1-multi-root.md), shared by
// lowering_multi_root_tests, codegen_multi_root_tests (the committed goldens under
// tests/golden/codegen/multi_root that codegen_multi_root_runtime_tests drives) and
// scene_multi_root_tests (the preview builds the same tree).
//
// - `Pair` returns two static roots: a fixed root count.
// - `Lines` returns a conditional root, a static root, a second conditional root and a list root:
//   its root count changes with its props.
// - `Nest` returns a static root, a `Lines` and a `Pair`: multi-root inside multi-root.
// - `Box` is an ordinary one-root component with a `children` slot.
// - `Host` places them among its own children: a `Lines` after a conditional sibling, a `Nest`,
//   a `Pair` as slot content of `Box`, and a `Pair` inside each row of a list template.

#pragma once

namespace multi_root_fixture {

inline constexpr const char* kPair = R"(type PairProps = { a: string };
export function Pair({ a }: PairProps) {
  return (
    <>
      <Text className="pair-a">{a}</Text>
      <Text className="pair-b">b</Text>
    </>
  );
}
)";

inline constexpr const char* kLines =
    R"(type LinesProps = { first?: string; second?: string; hideEmpty?: boolean; tags?: string[] };
export function Lines({ first = "", second = "", hideEmpty = false, tags = [] }: LinesProps) {
  return (
    <>
      {(!hideEmpty || first !== "") && <Text className="l1">{first}</Text>}
      <Text className="mid">mid</Text>
      {(!hideEmpty || second !== "") && <Text className="l2">{second}</Text>}
      {tags.map((tag) => <Text key={tag} className="tag">{tag}</Text>)}
    </>
  );
}
)";

inline constexpr const char* kNest = R"(import { Lines } from "./Lines";
import { Pair } from "./Pair";
type NestProps = { x: string };
export function Nest({ x }: NestProps) {
  return (
    <>
      <Text className="nest-head">head</Text>
      <Lines first={x} second="" hideEmpty={true} />
      <Pair a="nested" />
    </>
  );
}
)";

inline constexpr const char* kBox = R"(import { Children } from "tessera";
type BoxProps = { children: Children };
export function Box({ children }: BoxProps) {
  return <View className="box">{children}</View>;
}
)";

inline constexpr const char* kHost = R"(import { useState } from "tessera";
import { Box } from "./Box";
import { Lines } from "./Lines";
import { Nest } from "./Nest";
import { Pair } from "./Pair";
export function Host() {
  const [show, setShow] = useState<bool>(false);
  const [first, setFirst] = useState<string>("");
  const [tags, setTags] = useState<string[]>([]);
  const [rows, setRows] = useState<string[]>(["r1", "r2"]);
  return (
    <View className="host">
      {show && <Text className="before">before</Text>}
      <Lines first={first} second="two" hideEmpty={true} tags={tags} />
      <Text className="after">after</Text>
      <Nest x={first} />
      <Box>
        <Pair a="slot" />
        <Text className="slot-tail">tail</Text>
      </Box>
      <View className="rows">
        {rows.map((row) => (
          <View key={row} className="row">
            <Pair a={row} />
          </View>
        ))}
      </View>
    </View>
  );
}
)";

} // namespace multi_root_fixture
