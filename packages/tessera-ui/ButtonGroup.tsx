// SPDX-License-Identifier: MIT

// `ButtonGroup`, the joined row of related actions of the Instrument library (ADR-064, catalogue
// docs/design/component-catalogue/action.md, spec docs/specs/components/ButtonGroup.md). Children are
// `Button`s, `IconButton`s or `ToggleButton`s written in the Children slot; the group draws one
// shared rail and keeps them adjacent. It owns no state and adds no behavior: every control keeps its
// own press, focus and disabled handling. Parts and look: `button-group.css` (`tbg`).
//
// Accessibility: `role="group"` named by the required `label`. Unlike a Toolbar it is not a roving
// group: each control stays its own Tab stop (a button group is a visual join, not a composite
// widget).

import { Children } from "tessera";

export type ButtonGroupProps = { label: string; children: Children };

export function ButtonGroup({ label, children }: ButtonGroupProps) {
  return (
    <View role="group" aria-label={label} className="tbg">
      {children}
    </View>
  );
}
