// SPDX-License-Identifier: MIT
// Issue #1559 link audit: the no-hook baseline compiled into a minimal binary. Its binary must
// carry no behavior engine symbol at all (docs/design/hook-cost-ledger.md section 4).
export function Plain() {
  return <View><Text>x</Text></View>;
}
