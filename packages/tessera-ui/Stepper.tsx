// SPDX-License-Identifier: MIT

// `Stepper`, the labelled progress list of the Instrument library (V1 widget set, navigation family):
// a `list` of `Step`s (Step.tsx) in the Children slot, parts and look in `stepper.css`. It owns no
// state; the caller decides each Step's `state`. `orientation` is `horizontal` (default, steps in a
// row joined by a line) or `vertical` (steps stacked, the line runs down the marker column).
//
// Accessibility: `role="list"` named by `label`; each Step is a `listitem` whose name states its
// state, so progress never rests on colour alone. The current step reports `aria-current="step"`.
// A Stepper is not interactive and takes no focus.

import { Children } from "tessera";

export type StepperProps = { label: string; orientation?: string; children: Children };

export function Stepper({ label, orientation = "horizontal", children }: StepperProps) {
  return (
    <View role="list" aria-label={label} className={`tstp tstp-${orientation}`}>
      {children}
    </View>
  );
}
