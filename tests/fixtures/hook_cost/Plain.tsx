// The baseline of the hook cost ledger: a component that calls no hook. Every other file in this
// directory adds exactly one hook, and the ledger (tests/golden/perf/hook_cost.json) records the
// difference. See docs/design/hook-cost-ledger.md.
export function Plain() {
  return <View><Text>x</Text></View>;
}
