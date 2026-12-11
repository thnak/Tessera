// SPDX-License-Identifier: MIT

// The TSX of the named and indexed slot fixtures (ADR-131, docs/specs/ir-v1-slots.md), shared by
// lowering_named_slots_tests (lowering, validation, generated shape) and codegen_slots_tests (the
// committed goldens under tests/golden/codegen/slots that codegen_slots_runtime_tests drives).
//
// - `Shell` has two named slots (`header`, `footer`) whose wrappers draw only when the caller
//   passed content, plus `children`.
// - `Switcher` has an indexed slot and shows `panels[active]` between two static texts.
// - `Wrap` forwards its `children` into Shell's `children` after a static node, and its own
//   `title` slot into Shell's `header`.
// - `Page` fills all of them, with conditional and ternary named content and a conditional inside
//   forwarded content.

#pragma once

namespace slots_fixture {

inline constexpr const char* kShell = R"(import type { ReactNode } from "react";
import { Children } from "tessera";
type ShellProps = { header?: ReactNode; footer?: React.ReactNode; children: Children };
export function Shell({ header, footer, children }: ShellProps) {
  return (
    <View className="shell">
      {header && <View className="shell-header">{header}</View>}
      <View className="shell-body">{children}</View>
      {footer ? <View className="shell-footer">{footer}</View> : null}
    </View>
  );
}
)";

inline constexpr const char* kSwitcher = R"(import type { ReactNode } from "react";
type SwitcherProps = { active: int; panels: ReactNode[] };
export function Switcher({ active, panels }: SwitcherProps) {
  return (
    <View className="switcher">
      <Text>head</Text>
      {panels[active]}
      <Text>tail</Text>
    </View>
  );
}
)";

inline constexpr const char* kWrap = R"(import type { ReactNode } from "react";
import { Shell } from "./Shell";
type WrapProps = { title?: ReactNode; children?: ReactNode };
export function Wrap({ title, children }: WrapProps) {
  return (
    <Shell header={title}>
      <Text>lead</Text>
      {children}
    </Shell>
  );
}
)";

inline constexpr const char* kPage = R"(import { useState } from "tessera";
import { Shell } from "./Shell";
import { Switcher } from "./Switcher";
import { Wrap } from "./Wrap";
export function Page() {
  const [showHeader, setShowHeader] = useState<bool>(false);
  const [alt, setAlt] = useState<bool>(false);
  const [tab, setTab] = useState<int>(0);
  const [label, setLabel] = useState<string>("one");
  return (
    <View className="page">
      <Shell
        header={showHeader && <Text>{label}</Text>}
        footer={alt ? <Text>alt</Text> : <Text>main</Text>}
      >
        <Text>body</Text>
      </Shell>
      <Switcher active={tab} panels={[<Text>p0</Text>, <Text>{label}</Text>, <Text>p2</Text>]} />
      <Wrap title={<Text>wrapped</Text>}>
        <Text>inner</Text>
        {alt && <Text>extra</Text>}
      </Wrap>
    </View>
  );
}
)";

} // namespace slots_fixture
