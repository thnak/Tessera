// SPDX-License-Identifier: MIT

#pragma once

// The TSX of the codegen gaps the Voyage app hit (V-50, V-53): `Math.abs`/`floor`/`ceil`/`round`
// outside a Stage, and a `tabIndex` expression on a `View` and on a `Scroll`.
inline constexpr const char* kVoyageGapsSource = R"tsx(
import { useState } from "tessera";
const TABS = ["a", "b", "c"];
export function Gaps() {
  const [sel, setSel] = useState<int>(0);
  const [raw, setRaw] = useState<float>(Math.abs(-2.5));
  const [near, setNear] = useState<int>(Math.round(-2.5));
  const [n, setN] = useState<int>(-7);
  const [x, setX] = useState<float>(2.5);
  const step = () => {
    setRaw(Math.abs(0.0 - raw) + 1.0);
    setNear(Math.round(raw + 1.0) + Math.floor(raw) + Math.ceil(raw));
  };
  return (
    <View onClick={step}>
      <Text>{near}</Text>
      <Text>{Math.round(raw)}</Text>
      {TABS.map((t, i) => (
        <View key={t} role="tab" aria-label={t} tabIndex={i === sel ? 0 : -1} onClick={() => setSel(i)}>
          <Text>{t}</Text>
        </View>
      ))}
      <View role="button" aria-label="first" tabIndex={sel === 0 ? 0 : -1} />
      <Scroll role="group" aria-label="deck" tabIndex={0}>
        <View />
      </Scroll>
      <View style={{ width: Math.abs(n), zIndex: Math.round(x) }}>
        <Text>{Math.abs(n)}</Text>
        <Text>{Math.floor(Math.abs(n) * 1.5)}</Text>
        <Text>{Math.ceil(n) + Math.round(n)}</Text>
        <Text>{Math.max(Math.abs(n), Math.round(x))}</Text>
        <Text>{Math.min(Math.floor(x), n)}</Text>
        <Text>{Math.max(Math.abs(x), Math.floor(x))}</Text>
        <Text>{TABS[Math.floor(x)]}</Text>
        <Text>{`${Math.round(x)} km`}</Text>
      </View>
    </View>
  );
}
)tsx";
