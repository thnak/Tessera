// SPDX-License-Identifier: MIT
// Tessera event payload types the mock's callbacks use, declared on `react` for `tsc --noEmit`.
// The compiler recognises the same payload names as built-in event records (common-and-events.md
// section 2), so the annotations are identical in both the React mock and a Tessera port.
import "react";

declare module "react" {
  export interface TextTarget {
    value: string;
  }
  export interface TextChangeEvent {
    value: string;
    target: TextTarget;
  }
}
