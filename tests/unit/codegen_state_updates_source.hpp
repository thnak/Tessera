// SPDX-License-Identifier: MIT

#pragma once

// The TSX of the state-update tests, shared by the build-time emitter and the runtime test, which
// lowers it again to run the same handlers in the IR evaluator (state-updates-v1). The handlers
// are numbered in source order, so the comment on each names its generated method.
inline constexpr const char* kStateUpdatesSource = R"tsx(
import { useState, useEffect, useReducer } from "tessera";
interface Point { x: int; y: int }
interface Total { sum: int }
type TotalAction = { type: "add" } | { type: "double" };
function totalReducer(s: Total, action: TotalAction): Total {
  switch (action.type) {
    case "add": return { sum: s.sum + 1 };
    case "double": return { sum: s.sum * 2 };
    default: return { sum: s.sum };
  }
}
// A module constant list: one static object, read by a `.map`, an index, a `for...of` and more.
const TABS = ["Overview", "Details"];
export function Constants() {
  const [active, setActive] = useState<int>(0);
  const [seen, setSeen] = useState<string>("");
  return (
    <View onClick={() => { for (const t of TABS) setSeen(t); }}>
      <Text>{TABS[active]}</Text>
      <Text>{seen}</Text>
      {TABS.filter((t) => t !== seen).map((t) => <Text key={t}>{t}</Text>)}
      {TABS.map((t, i) => <Button key={t} onClick={() => setActive(i)}>{t}</Button>)}
      {[...TABS, "More"].map((t) => <Text key={t}>{t}</Text>)}
    </View>
  );
}
// Early `return`, `switch`, a fall-through label and `null`: conditional roots under a fragment.
type Label = "start" | "more";
export function Guard() {
  const [step, setStep] = useState<int>(0);
  const [first, setFirst] = useState<Label>("start");
  if (step === 0) {
    return <Button onClick={() => setStep(1)}>{first}</Button>;
  }
  const next = step + 1;
  switch (step) {
    case 1:
    case 2:
      return <Button onClick={() => setStep(next)}>more</Button>;
    case 3: {
      return <Button onClick={() => setStep(4)}>last</Button>;
    }
    default:
      return step === 4 ? <Button onClick={() => setStep(5)}>done</Button> : null;
  }
}
// A component that returns early is placed like any other: as a list row and conditionally.
function Chip({ label, hidden }: { label: string; hidden: boolean }) {
  if (hidden) return null;
  return <Text>{label}</Text>;
}
export function Chips() {
  const [step, setStep] = useState<int>(0);
  return (
    <View onClick={() => setStep(step + 1)}>
      {TABS.map((t, i) => <Chip key={t} label={t} hidden={i === step} />)}
      {step === 0 && <Chip label="first" hidden={false} />}
      <Chip label="last" hidden={step > 1} />
    </View>
  );
}
export function Updates() {
  const [n, setN] = useState<int>(0);
  const [seen, setSeen] = useState<int>(-1);
  const [names, setNames] = useState<string[]>([]);
  const [point, setPoint] = useState<Point>({ x: 0, y: 0 });
  const twice = () => { setN(n + 1); setN(n + 1); setSeen(n); };
  const twiceUpdater = () => { setN((v) => v + 1); setN((v) => v + 1); setSeen(n); };
  const mixed = () => { setN(n + 5); setN((v) => { return v * 2; }); setN((v) => v + n); };
  const append = () => { setNames((l) => [...l, "a"]); setNames((l) => [...l, "bc"]); };
  const move = () => {
    setPoint((p) => ({ ...p, x: p.x + 1 }));
    setPoint((p) => ({ ...p, y: p.x + 10 }));
  };
  const replace = () => { setPoint({ ...point, x: 7 }); setPoint({ ...point, y: 8 }); };
  const branch = () => { setN(0); if (n > 0) { setSeen(100 + n); } };
  const loop = () => { for (const name of names) { setN((v) => v + 1); setSeen(seen + 1); } };
  return (
    <View onClick={() => { setN(n + 1); setSeen(n); }}>
      <Button onClick={twice}>1</Button>
      <Button onClick={twiceUpdater}>2</Button>
      <Button onClick={mixed}>3</Button>
      <Button onClick={append}>4</Button>
      <Button onClick={move}>5</Button>
      <Button onClick={replace}>6</Button>
      <Button onClick={branch}>7</Button>
      <Button onClick={loop}>8</Button>
      <Text>{n}</Text>
      <Text>{point.x}</Text>
      <Text>{point.y}</Text>
      <Text>{length(names)}</Text>
    </View>
  );
}
export function Reducing() {
  const [total, dispatch] = useReducer(totalReducer, { sum: 1 });
  return (
    <Button onClick={() => {
      dispatch({ type: "add" }); dispatch({ type: "double" }); dispatch({ type: "add" });
    }}>{total.sum}</Button>
  );
}
export function Effects() {
  const [a, setA] = useState<int>(0);
  const [b, setB] = useState<int>(0);
  const [stale, setStale] = useState<int>(0);
  const [live, setLive] = useState<int>(0);
  const tick = () => { setStale(stale + 1); setLive((v) => v + 1); };
  useEffect(() => { if (a === 1 && b === 0) { setB(b + 10); } }, [a, b]);
  useEffect(() => { if (a === 1 && b === 0) { setB(b + 100); } }, [a, b]);
  useEffect(() => {
    const id = setInterval(tick, 100);
    return () => clearInterval(id);
  }, []);
  return <Button onClick={() => { setA(1); }}>{b}</Button>;
}
export function Latest({ step }: { step: int }) {
  const [n, setN] = useState<int>(0);
  const [sum, setSum] = useState<int>(0);
  const [last, setLast] = useState<int>(-1);
  const add = () => { setSum(sum + n * step); setSum(sum + n * step); };
  useInterval(add, 100);
  useTimeout(() => setLast(n), 250);
  return <Button onClick={() => setN(n + 1)}>{sum + last}</Button>;
}
)tsx";
