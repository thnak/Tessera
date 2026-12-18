// SPDX-License-Identifier: MIT
// Issue #1559 link audit: one component using one behavior hook. Its binary must carry only the
// press_feedback behavior, not the other behaviors or the name registry
// (docs/design/hook-cost-ledger.md section 4).
import { usePressFeedback, useRef } from "tessera";

export function Press() {
  const target = useRef<View>(null);
  const press = usePressFeedback(target);
  return <View ref={target}><Text>{press.pressed ? "pressed" : "idle"}</Text></View>;
}
