// SPDX-License-Identifier: MIT
//
// Late-mounted component trees (codegen_late_mount_runtime). `Page` reads a service and `Late`
// sets state in a mount effect, so both learn their value only after build(), and hand it down two
// or three component levels. Each is mounted under a route, a conditional, slot content and a list.

import { Routes, Route, useLocation } from "react-router-dom";
import { Children, useEffect, useState } from "tessera";

export type LeafProps = { label: string };
export function Leaf({ label }: LeafProps) {
  return <Text>{`leaf=${label}`}</Text>;
}

export type MidProps = { title: string };
export function Mid({ title }: MidProps) {
  return <View><Leaf label={title} /></View>;
}

export type DeepProps = { title: string };
export function Deep({ title }: DeepProps) {
  return <View><Mid title={title} /></View>;
}

export function Page() {
  const { pathname } = useLocation();
  return <View><Deep title={pathname} /></View>;
}

export function Late() {
  const [phase, setPhase] = useState<string>("built");
  useEffect(() => { setPhase("mounted"); }, []);
  return <View><Deep title={phase} /></View>;
}

// A late component whose own conditional and list appear only after its mount effect.
export function Nest() {
  const [phase, setPhase] = useState<string>("built");
  const [items, setItems] = useState<string[]>([]);
  useEffect(() => { setPhase("mounted"); setItems(["x"]); }, []);
  return <View>
    {phase === "mounted" && <Mid title={phase} />}
    {items.map((item) => <Mid key={item} title={item} />)}
  </View>;
}

export type BoxProps = { children: Children };
export function Box({ children }: BoxProps) {
  return <View>{children}</View>;
}

export function Routed() {
  return <View>
    <Routes>
      <Route path="/" element={<Text>home</Text>} />
      <Route path="/page" element={<Page />} />
      <Route path="/late" element={<Late />} />
      <Route path="/nest" element={<Nest />} />
    </Routes>
  </View>;
}

export function Fixed() {
  return <View><Late /></View>;
}

export function Branches() {
  const [open, setOpen] = useState<bool>(false);
  return <View>
    {open && <Page />}
    {open && <Late />}
    <Box>{open && <Late />}</Box>
  </View>;
}

export function Rows() {
  const [rows, setRows] = useState<string[]>([]);
  return <View>
    {rows.map((row) => <Late key={row} />)}
  </View>;
}

export function PageRows() {
  const [rows, setRows] = useState<string[]>([]);
  return <View>
    {rows.map((row) => <Page key={row} />)}
  </View>;
}
